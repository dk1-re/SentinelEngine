"""CPU PPO with a mixed opponent pool and periodically frozen self-play snapshots."""
import argparse
import copy
import csv
import json
from pathlib import Path
import time

import numpy as np
import torch
from torch import nn
from arena import Batch, N_FEATURES, N_ACTIONS

HIDDEN = 48
GAMMA, LAMBDA, CLIP = 0.97, 0.92, 0.2


def mlp(out, inputs=N_FEATURES):
    return nn.Sequential(nn.Linear(inputs, HIDDEN), nn.Tanh(), nn.Linear(HIDDEN, out))


def export(actor, path):
    """Write just the actor, in explicit row-major order."""
    with path.open("x", encoding="ascii", newline="\n") as out:
        out.write(f"SE_POLICY 1 {actor[0].in_features} {HIDDEN} {actor[-1].out_features}\n")
        for parameter in actor.parameters():
            a = parameter.detach().numpy()
            if not np.isfinite(a).all():
                raise ArithmeticError("non-finite weights")
            np.savetxt(out, a.reshape(-1, a.shape[-1]), fmt="%.9g")


def masked(model, obs, legal):
    return model(obs).masked_fill(~legal, -1e9)


def choose(logits):
    return torch.multinomial(logits.softmax(-1), 1).squeeze(1)


def logprob(logits, a):
    return logits.log_softmax(-1).gather(1, a.unsqueeze(-1)).squeeze(-1)


def advantages(rewards, values, done, bootstrap):
    adv = torch.zeros_like(rewards)
    carry = torch.zeros_like(bootstrap)
    for t in reversed(range(len(adv))):
        cont = GAMMA * (~done[t])
        delta = rewards[t] + cont * bootstrap - values[t]
        carry = delta + cont * LAMBDA * carry
        adv[t] = carry
        bootstrap = values[t]
    return adv


def optimize(cfg, update, actor, critic, parameters, optimizer, records, next_obs):
    with torch.no_grad():
        bootstrap = critic(next_obs).squeeze(-1)
        obs, valid, action, prev, values, rewards, done = map(torch.stack, zip(*records))
        adv = advantages(rewards, values, done, bootstrap)
        target = (adv + values).flatten()
        adv = ((adv-adv.mean())/(adv.std()+1e-6)).flatten()
        obs = obs.flatten(0, 1)
        valid = valid.flatten(0, 1)
        action, prev = action.flatten(), prev.flatten()
    multiplier = 1 - .8*(update-1)/cfg.updates
    optimizer.param_groups[0]["lr"] = cfg.lr * multiplier
    metrics = []
    for _ in range(4):
        for idx in torch.randperm(len(action)).split(512):
            logits = masked(actor, obs[idx], valid[idx])
            ratio = (logprob(logits, action[idx])-prev[idx]).exp()
            surrogate = torch.minimum(ratio*adv[idx], ratio.clamp(1-CLIP, 1+CLIP)*adv[idx])
            entropy = -(logits.softmax(-1)*logits.log_softmax(-1)).sum(-1).mean()
            value_loss = (critic(obs[idx]).squeeze(-1)-target[idx]).square().mean()
            loss = -surrogate.mean() + .5*value_loss - .018*multiplier*entropy
            optimizer.zero_grad(set_to_none=True)
            loss.backward()
            nn.utils.clip_grad_norm_(parameters, .5, error_if_nonfinite=True)
            optimizer.step()
            metrics.append((entropy.item(), value_loss.item(), ((ratio-1).abs()>CLIP).float().mean().item()))
    m = np.mean(metrics, axis=0)
    return m, rewards


def run(cfg, env):
    rng = np.random.default_rng(cfg.seed)
    torch.set_num_threads(1)
    torch.manual_seed(cfg.seed)
    actor, critic = mlp(N_ACTIONS), mlp(1)
    parameters = list(actor.parameters()) + list(critic.parameters())
    optimizer = torch.optim.Adam(parameters, lr=cfg.lr)
    frozen = copy.deepcopy(actor).eval()
    export(actor, cfg.output / "initial.policy")
    n = env.size
    rows = np.arange(n)
    sides, rivals = np.empty(n, np.int64), np.empty(n, np.int64)

    def restart(ids):
        k = len(ids)
        if not k:
            return
        # Training seeds are below 1,000,000. Maps 3 and 4 are held out.
        env.reset(rng.integers(0, 1_000_000, k), rng.integers(0, 3, k),
                  rng.integers(7, 12, k), rows=ids)
        sides[ids] = rng.integers(0, 2, k)
        rivals[ids] = rng.choice(5, size=k, p=(.06, .14, .24, .21, .35))

    def observe():
        obs, legal, scripts = env.read()
        def view(data, player):
            return torch.from_numpy(data[rows, player])
        return view(obs, sides), view(legal, sides), view(obs, 1-sides), view(legal, 1-sides), scripts

    restart(rows)
    started = time.perf_counter()
    games = self_games = 0
    with (cfg.output / "learning.csv").open("x", newline="", encoding="ascii") as log:
        writer = csv.writer(log)
        writer.writerow(("update", "transitions", "episodes", "self_play", "rollout_wins",
                         "rollout_draws", "rollout_losses", "mean_reward", "entropy", "value_loss",
                         "clip_fraction", "opponent_version"))
        revision = 0
        for update in range(1, cfg.updates + 1):
            records = []
            wins = draws = losses = 0
            with torch.no_grad():
                for _ in range(cfg.horizon):
                    obs, valid, other, their_mask, scripts = observe()
                    logits = masked(actor, obs, valid)
                    action = choose(logits)
                    enemy = scripts[rows, 1-sides, np.minimum(3, rivals)]
                    mirror = rivals == 4
                    if mirror.any():
                        enemy[mirror] = choose(masked(frozen, other[mirror], their_mask[mirror])).numpy()
                    pair = np.empty((n, 2), np.int32)
                    pair[rows, sides] = action.numpy()
                    pair[rows, 1-sides] = enemy
                    reward, stats = env.step(pair)
                    done = stats[:, 0] != 0
                    ids = rows[done]
                    outcome = stats[ids, 0]
                    w = int((outcome == sides[ids]+1).sum())
                    d = int((outcome == 3).sum())
                    wins += w
                    draws += d
                    losses += len(ids)-w-d
                    games += len(ids)
                    self_games += int(mirror[ids].sum())
                    records.append((obs, valid, action, logprob(logits, action), critic(obs).squeeze(-1),
                                    torch.from_numpy(reward[rows, sides]), torch.from_numpy(done)))
                    restart(ids)
            m, rewards = optimize(cfg, update, actor, critic, parameters, optimizer, records, observe()[0])
            writer.writerow((update, update*n*cfg.horizon, games, self_games, wins, draws, losses,
                             f"{rewards.mean().item():.7f}", *(f"{v:.6f}" for v in m), revision))
            log.flush()
            if update % 10 == 0 or update == cfg.updates:
                print(f"update={update} games={games} self={self_games} rollout={wins}/{draws}/{losses} "
                      f"entropy={m[0]:.3f} elapsed={time.perf_counter()-started:.1f}s", flush=True)
            if update == cfg.updates//2:
                export(actor, cfg.output / "middle.policy")
            if update % 10 == 0:
                frozen.load_state_dict(actor.state_dict())
                revision = update
    export(actor, cfg.output / "final.policy")
    info = dict(algorithm="PPO", seed=cfg.seed, batch=n, horizon=cfg.horizon, updates=cfg.updates,
                gamma=GAMMA, gae_lambda=LAMBDA, clip=CLIP, learning_rate=cfg.lr,
                transitions=cfg.updates*n*cfg.horizon, episodes=games, self_play=self_games,
                torch=torch.__version__, numpy=np.__version__, seconds=round(time.perf_counter()-started, 3))
    (cfg.output / "run.json").write_text(json.dumps(info, indent=2)+"\n", encoding="utf8")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--library", type=Path)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--updates", type=int, default=180)
    parser.add_argument("--batch", type=int, default=256)
    parser.add_argument("--horizon", type=int, default=32)
    parser.add_argument("--seed", type=int, default=20261222)
    parser.add_argument("--lr", type=float, default=.001)
    args = parser.parse_args()
    if not 2 <= args.updates <= 5000 or not 2 <= args.horizon <= 256 or not 1 <= args.batch <= 4096:
        parser.error("updates 2..5000, horizon 2..256, batch 1..4096")
    with Batch(args.batch, args.library) as batch:
        args.output.mkdir(parents=True, exist_ok=False)
        run(args, batch)
