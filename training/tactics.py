"""Train the enemy squad against three simulated pilots in the real campaign."""
import argparse
import ctypes as ct
import json
from pathlib import Path
import sys
import time

import numpy as np
import torch

from train import GAMMA, LAMBDA, CLIP, mlp, masked, choose, logprob, export, optimize

ROOT = Path(__file__).resolve().parents[1]
LIB = {"win32": "sentinel_tactics.dll", "darwin": "libsentinel_tactics.dylib"}.get(
    sys.platform, "libsentinel_tactics.so")
FEATURES, ACTIONS = 24, 5


def check(code):
    if code:
        raise RuntimeError(f"campaign API rejected request ({code})")


class Battles:
    def __init__(self, count, workers, library):
        self.n = count
        self.lib = dll = ct.CDLL(str(Path(library).resolve()))
        if dll.tac_version() != 1:
            raise RuntimeError("incompatible tactical API")
        integer = np.ctypeslib.ndpointer(np.int32, flags=("C_CONTIGUOUS", "ALIGNED"))
        real = np.ctypeslib.ndpointer(np.float32, flags=("C_CONTIGUOUS", "ALIGNED"))
        prefix = [ct.c_void_p, ct.c_int]
        dll.tac_create.argtypes = [ct.c_int, ct.c_int, ct.c_char_p, ct.c_int]
        dll.tac_create.restype = ct.c_void_p
        dll.tac_destroy.argtypes = [ct.c_void_p]
        dll.tac_destroy.restype = None
        dll.tac_reset.argtypes = prefix + [integer]
        dll.tac_read.argtypes = prefix + [real, integer]
        dll.tac_step.argtypes = prefix + [integer, real, integer]
        dll.tac_predict.argtypes = [ct.c_char_p, ct.c_int, ct.c_int, real, integer, real]
        levels = (ROOT / "assets/relay07/front/sectors.json").read_bytes()
        self.ptr = dll.tac_create(count, workers, levels, len(levels))
        if not self.ptr:
            raise RuntimeError("failed to create campaign simulator")

    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.lib.tac_destroy(self.ptr)
        self.ptr = None

    def restart(self, rng, indices):
        count = len(indices)
        if not count:
            return
        rules = np.full((self.n, 3), -1, dtype=np.int32)
        rules[indices, 0] = rng.integers(1, 1_000_000, count)
        rules[indices, 1] = rng.integers(0, 3, count)
        rules[indices, 2] = rng.integers(0, 3, count)
        check(self.lib.tac_reset(self.ptr, self.n, rules))

    def observe(self):
        obs = np.empty((self.n, FEATURES), np.float32)
        mask = np.empty((self.n, ACTIONS), np.int32)
        check(self.lib.tac_read(self.ptr, self.n, obs, mask))
        return torch.from_numpy(obs), torch.from_numpy(mask.astype(bool))

    def step(self, action):
        a = np.ascontiguousarray(action, dtype=np.int32)
        if a.shape != (self.n,):
            raise ValueError("one action required per battle")
        reward = np.empty(self.n, np.float32)
        results = np.empty((self.n, 5), np.int32)
        check(self.lib.tac_step(self.ptr, self.n, a, reward, results))
        return torch.from_numpy(reward), results

    def verify(self, actor, samples, file):
        obs, valid = (torch.cat(group) for group in zip(*samples))
        with torch.no_grad():
            expected = masked(actor, obs, valid).softmax(-1).numpy()
        predicted = np.empty_like(expected)
        model = file.read_bytes()
        check(self.lib.tac_predict(model, len(model), len(obs), obs.numpy(),
                                   valid.numpy().astype(np.int32), predicted))
        error = float(np.abs(predicted - expected).max())
        same = int((predicted.argmax(1) == expected.argmax(1)).sum())
        if not np.isfinite(error) or error > 1e-5 or same != len(obs):
            raise AssertionError(f"export mismatch {same}/{len(obs)}, error={error}")
        return dict(checked=len(obs), identical=same, max_error=error)


def train(cfg, battles):
    rng = np.random.default_rng(cfg.seed)
    torch.set_num_threads(1)
    torch.manual_seed(cfg.seed)
    actor, critic = mlp(ACTIONS, FEATURES), mlp(1, FEATURES)
    params = list(actor.parameters()) + list(critic.parameters())
    optimizer = torch.optim.Adam(params, lr=cfg.lr)
    export(actor, cfg.output / "initial.policy")
    battles.restart(rng, np.arange(cfg.batch))
    ticks = 0
    previous = np.zeros(cfg.batch, np.int32)
    results = np.zeros(4, np.int64)
    samples = []
    start = time.perf_counter()
    with (cfg.output / "training.csv").open("x", encoding="ascii", newline="") as log:
        log.write("update,samples,ticks,player_wins,enemy_wins,timeouts,reward,entropy,value_loss,clip\n")
        for update in range(1, cfg.updates + 1):
            records = []
            with torch.no_grad():
                for _ in range(cfg.horizon):
                    obs, valid = battles.observe()
                    logits = masked(actor, obs, valid)
                    action = choose(logits)
                    reward, stats = battles.step(action.numpy())
                    done = stats[:, 0] != 0
                    results += np.bincount(stats[:, 0], minlength=4)
                    ticks += int((stats[:, 1] - previous).sum())
                    previous = np.where(done, 0, stats[:, 1])
                    records.append((obs, valid, action, logprob(logits, action),
                                    critic(obs).squeeze(1), reward, torch.from_numpy(done)))
                    if len(samples) * cfg.batch < 4096:
                        samples.append((obs, valid))
                    battles.restart(rng, np.flatnonzero(done))
            m, rewards = optimize(cfg, update, actor, critic, params, optimizer, records, battles.observe()[0])
            count = update * cfg.batch * cfg.horizon
            log.write(f"{update},{count},{ticks},{results[1]},{results[2]},{results[3]},"
                      f"{rewards.mean().item():.7f},{m[0]:.6f},{m[1]:.6f},{m[2]:.6f}\n")
            log.flush()
            if update % 10 == 0 or update in (1, cfg.updates):
                print(f"{update} updates, {ticks} ticks, results={results[1:]}, "
                      f"entropy={m[0]:.3f}, {time.perf_counter()-start:.1f}s", flush=True)
            if update == cfg.updates // 2:
                export(actor, cfg.output / "middle.policy")
    final = cfg.output / "squad.policy"
    export(actor, final)
    report = dict(algorithm="PPO", seed=cfg.seed, batch=cfg.batch, horizon=cfg.horizon,
                  workers=cfg.workers, updates=cfg.updates, gamma=GAMMA, gae_lambda=LAMBDA, clip=CLIP,
                  lr=cfg.lr, samples=count, ticks=ticks, player_wins=int(results[1]),
                  enemy_wins=int(results[2]), timeouts=int(results[3]), torch=torch.__version__,
                  numpy=np.__version__, **battles.verify(actor, samples, final))
    (cfg.output / "run.json").write_text(json.dumps(report, indent=2)+"\n", encoding="utf8")
    print(report)


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--library", type=Path, default=ROOT / "bin" / LIB)
    p.add_argument("--output", type=Path, required=True)
    p.add_argument("--batch", type=int, default=64)
    p.add_argument("--workers", type=int, default=6)
    p.add_argument("--horizon", type=int, default=24)
    p.add_argument("--updates", type=int, default=120)
    p.add_argument("--seed", type=int, default=122721)
    p.add_argument("--lr", type=float, default=.0015)
    args = p.parse_args()
    if not (2 <= args.batch <= 256 and 1 <= args.workers <= 16 and
            2 <= args.updates <= 5000 and 2 <= args.horizon <= 256 and
            0 < args.lr <= .1 and 0 <= args.seed <= 2**32-1):
        p.error("unsupported training configuration")
    with Battles(args.batch, args.workers, args.library) as batch:
        args.output.mkdir(parents=True, exist_ok=False)
        train(args, batch)
