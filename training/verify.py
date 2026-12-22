"""Cross-check native inference, reset isolation, masks and Gymnasium semantics."""
import argparse
import ctypes as ct
from pathlib import Path

import numpy as np
import torch
from gymnasium.utils.env_checker import check_env

from arena import Batch, gym_env, N_ACTIONS, N_FEATURES
from train import HIDDEN, masked, mlp


def validate_actor(env, path, x, legal):
    raw = path.read_bytes()
    assert raw.splitlines()[0].split() == b"SE_POLICY 1 32 48 6".split()
    values = np.asarray(raw.split()[5:], np.float32)
    model = mlp(N_ACTIONS)
    offset = 0
    with torch.no_grad():
        for param in model.parameters():
            n = param.numel()
            param.copy_(torch.from_numpy(values[offset:offset+n]).reshape_as(param))
            offset += n
        assert offset == len(values)
        ref = masked(model, torch.from_numpy(x), torch.from_numpy(legal)).softmax(-1).numpy()
    f = env.lib.arena_predict
    floats = np.ctypeslib.ndpointer(dtype=np.float32, flags="C_CONTIGUOUS")
    ints = np.ctypeslib.ndpointer(dtype=np.int32, flags="C_CONTIGUOUS")
    f.argtypes = [ct.c_char_p, ct.c_int, ct.c_int, floats, ints, floats]
    actual = np.zeros_like(ref)
    assert f(raw, len(raw), len(x), x, legal.astype(np.int32), actual) == 0
    assert np.count_nonzero(actual[~legal]) == 0
    error = float(np.abs(actual-ref).max())
    chosen = np.count_nonzero(ref.argmax(1) == actual.argmax(1))
    assert error < 2e-5 and chosen == len(x)
    print(f"{path.name} max_probability_error={error:.8g} decisions={chosen}/{len(x)}")


def check_library(library, directory):
    torch.set_num_threads(1)
    rng = np.random.default_rng(11)
    with Batch(64, library) as env:
        env.reset(np.arange(env.size, dtype=np.int32), np.arange(env.size) % 5)
        original, valid, _ = env.read()
        bad = np.zeros((env.size, 2), np.int32)
        bad[-1, -1] = 5
        try:
            env.step(bad)
        except ValueError:
            pass
        else:
            raise AssertionError("missing action validation")
        assert np.array_equal(original, env.read()[0])
        states, masks = [], []
        for _ in range(32):
            obs, legal, bots = env.read()
            assert obs.shape == (64, 2, N_FEATURES)
            states.append(obs)
            masks.append(legal)
            reward, stats = env.step(bots[:, :, int(rng.integers(4))])
            assert np.all(reward[:, 0] == -reward[:, 1])
            done = np.flatnonzero(stats[:, 0])
            if done.size:
                before = env.read()[0]
                env.reset(rng.integers(10**6, size=len(done)), 2, rows=done)
                keep = stats[:, 0] == 0
                assert np.array_equal(before[keep], env.read()[0][keep])
        x = np.concatenate(states).reshape(-1, N_FEATURES)
        legal = np.concatenate(masks).reshape(-1, N_ACTIONS)
        for name in ("initial", "middle", "final"):
            validate_actor(env, directory / f"{name}.policy", x, legal)
        print("batch_reset=ok atomic_validation=ok zero_sum=ok")
    for side in (0, 1):
        env = gym_env(library, "duelist", side)
        try:
            check_env(env, skip_render_check=True, skip_close_check=True)
            _, info = env.reset(seed=441, options={"map": 4})
            for turn in range(48):
                _, _, terminal, truncated, info = env.step(int(np.flatnonzero(info["action_mask"])[-1]))
                if terminal:
                    break
            assert terminal and not truncated
            print(f"gym_side={side} turns={turn+1} outcome={info['outcome']} check=passed")
        finally:
            env.close()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--library", type=Path)
    parser.add_argument("--policies", type=Path, default=Path(__file__).resolve().parents[1]
                        / "assets" / "relay07" / "front" / "policies")
    args = parser.parse_args()
    if not __debug__:
        raise RuntimeError("run verification with Python assertions enabled")
    check_library(args.library, args.policies)
