"""NumPy front end to the same simultaneous-turn duel that runs in SentinelFront."""
from __future__ import annotations
import ctypes as ct
from pathlib import Path
import sys
import numpy as np

N_FEATURES, N_ACTIONS = 32, 6
SCRIPTS = ("random", "rush", "keeper", "duelist")
ACTIONS = ("claim", "hunt", "evade", "fire", "guard", "pulse")


def default_library():
    name = {"win32": "sentinel_arena.dll", "darwin": "libsentinel_arena.dylib"}.get(
        sys.platform, "libsentinel_arena.so")
    return Path(__file__).resolve().parents[1] / "bin" / name


def bind(path):
    lib = ct.CDLL(str(Path(path or default_library()).resolve()))
    if lib.arena_version() != 1:
        raise RuntimeError("arena ABI mismatch")
    integer = np.ctypeslib.ndpointer(dtype=np.int32, flags=("C_CONTIGUOUS", "ALIGNED"))
    real = np.ctypeslib.ndpointer(dtype=np.float32, flags=("C_CONTIGUOUS", "ALIGNED"))
    lib.arena_create.argtypes = [ct.c_int]
    lib.arena_create.restype = ct.c_void_p
    lib.arena_destroy.argtypes = [ct.c_void_p]
    lib.arena_destroy.restype = None
    prefix = [ct.c_void_p, ct.c_int]
    lib.arena_reset.argtypes = prefix + [integer]
    lib.arena_read.argtypes = prefix + [real, integer, integer]
    lib.arena_step.argtypes = prefix + [integer, real, integer]
    return lib


class Batch:
    """Rows must be reset after termination. Methods return owned arrays."""
    def __init__(self, size, library=None):
        self.size = int(size)
        if not 1 <= self.size <= 4096:
            raise ValueError("batch size must be 1..4096")
        self.lib = bind(library)
        self.handle = self.lib.arena_create(self.size)
        if not self.handle:
            raise RuntimeError("could not allocate batch")

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.close()

    def close(self):
        if self.handle:
            self.lib.arena_destroy(self.handle)
            self.handle = None

    def reset(self, seeds, maps=0, goals=9, rows=None):
        index = np.arange(self.size) if rows is None else np.asarray(rows)
        if index.ndim != 1 or index.dtype.kind not in "iu" or np.any((index < 0) | (index >= self.size)):
            raise ValueError("invalid reset indices")
        rules = np.full((self.size, 3), -1, np.int32)
        for j, values in enumerate((seeds, maps, goals)):
            v = np.asarray(values)
            low, high = ((0, 2**32 - 1), (0, 4), (5, 16))[j]
            if v.dtype.kind not in "iu" or np.any((v < low) | (v > high)):
                raise ValueError("invalid duel rules")
            rules[index, j] = v.astype(np.int32)
        if self.lib.arena_reset(self.handle, self.size, rules):
            raise ValueError("could not reset arena")

    def read(self):
        obs = np.empty((self.size, 2, N_FEATURES), np.float32)
        legal = np.empty((self.size, 2, N_ACTIONS), np.int32)
        scripts = np.empty((self.size, 2, len(SCRIPTS)), np.int32)
        if self.lib.arena_read(self.handle, self.size, obs, legal, scripts):
            raise RuntimeError("cannot observe closed arena")
        return obs, legal.astype(bool), scripts

    def step(self, actions):
        actions = np.asarray(actions)
        if (actions.shape != (self.size, 2) or actions.dtype.kind not in "iu"
                or np.any((actions < 0) | (actions >= N_ACTIONS))):
            raise ValueError("expected integer actions [N,2] in 0..5")
        rewards = np.empty((self.size, 2), np.float32)
        stats = np.empty((self.size, 6), np.int32)
        if self.lib.arena_step(self.handle, self.size, np.ascontiguousarray(actions, np.int32), rewards, stats):
            raise ValueError("illegal action, finished row or closed arena")
        return rewards, stats


def gym_env(library=None, opponent="keeper", side=0):
    """Return a single-agent Gymnasium environment against a native controller."""
    import gymnasium as gym
    if side not in (0, 1) or opponent not in SCRIPTS:
        raise ValueError("unknown player or opponent")

    class Duel(gym.Env):
        metadata = {"render_modes": []}

        def __init__(self):
            self.batch = Batch(1, library)
            self.action_space = gym.spaces.Discrete(N_ACTIONS)
            self.observation_space = gym.spaces.Box(-2, 2, shape=(N_FEATURES,), dtype=np.float32)
            self.active = False

        def _read(self):
            obs, mask, scripts = self.batch.read()
            self.valid = mask[0, side]
            self.other = int(scripts[0, 1-side, SCRIPTS.index(opponent)])
            return obs[0, side], {"action_mask": self.valid.copy()}

        def reset(self, *, seed=None, options=None):
            super().reset(seed=seed)
            opt = options or {}
            self.batch.reset(int(self.np_random.integers(0, 2**31)), opt.get("map", 0), opt.get("goal", 9))
            self.active = True
            return self._read()

        def step(self, action):
            if not self.active:
                raise gym.error.ResetNeeded("reset before stepping")
            if not self.action_space.contains(action):
                raise ValueError("action outside space")
            # A vanilla Gym random sampler can ignore masks. Resolve such actions
            # to the always-valid claim and surface the substitution in info.
            requested = int(action)
            actual = requested if self.valid[requested] else 0
            actions = [[actual, self.other]] if side == 0 else [[self.other, actual]]
            reward, stats = self.batch.step(actions)
            self.active = not bool(stats[0, 0])
            obs, info = self._read()
            info.update(executed=actual, outcome=int(stats[0, 0]), turn=int(stats[0, 1]))
            return obs, float(reward[0, side]), not self.active, False, info

        def close(self):
            self.batch.close()

    return Duel()
