"""Paired campaign evaluation. All observations come from the native campaign executable."""
import argparse
import csv
from io import StringIO
from pathlib import Path
import statistics
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
DEFAULT = ROOT / "bin" / ("SentinelAI.exe" if sys.platform == "win32" else "SentinelAI")
MODES = ("classic", "shadow", "hybrid", "adaptive")
PILOTS = ("cadet", "line", "ace")


def invoke(exe, *args):
    proc = subprocess.run([str(exe), *map(str, args)], stdout=subprocess.PIPE,
                          check=True, text=True, encoding="ascii")
    return list(csv.DictReader(StringIO(proc.stdout)))


def save(folder, name, rows):
    with (folder / name).open("x", encoding="ascii", newline="") as f:
        out = csv.DictWriter(f, fieldnames=rows[0].keys(), lineterminator="\n")
        out.writeheader()
        out.writerows(rows)


def key(row):
    return int(row["seed"]), row["pilot"], int(row["sector"])


def verify(rows, count, first):
    expected = {(s, p, m) for s in range(first, first + count) for p in PILOTS for m in (1, 2, 3)}
    by_mode = {mode: {key(r): r for r in rows if r["mode"] == mode} for mode in MODES}
    if len(rows) != len(expected)*4 or any(set(group) != expected for group in by_mode.values()):
        raise ValueError("incomplete or duplicated trial groups")
    for k in expected:
        base, shadow = by_mode["classic"][k], by_mode["shadow"][k]
        if base["checksum"] != shadow["checksum"] or int(shadow["committed"]):
            raise ValueError(f"shadow changed battle {k}")
    for r in rows:
        if r["result"] not in ("won", "lost", "timeout"):
            raise ValueError("unknown terminal state")
        if sum(int(r[x]) for x in ("roles", "close", "pincer", "dodge", "siege")) != int(r["samples"]):
            raise ValueError("invalid action accounting")
    return by_mode


def summarize(by_mode):
    rows = []
    for mode, table in by_mode.items():
        for sector in (0, 1, 2, 3):
            for pilot in ("all", *PILOTS):
                keys = sorted(k for k in table if (not sector or k[2] == sector) and
                              (pilot == "all" or k[1] == pilot))
                rows_here = [table[k] for k in keys]
                win = sum(r["result"] == "won" for r in rows_here)
                loss = sum(r["result"] == "lost" for r in rows_here)
                n = len(rows_here)
                def changes(old, new):
                    return sum(by_mode["classic"][k]["result"] == old and
                               table[k]["result"] == new for k in keys)
                def mean(col, scale=1):
                    return round(statistics.mean(int(r[col]) for r in rows_here)/scale, 3)
                rows.append(dict(mode=mode, sector=sector or "all", pilot=pilot, runs=n,
                                 pilot_wins=win, enemy_wins=loss, timeout=n-win-loss,
                                 enemy_win_pct=round(100*loss/n, 3),
                                 won_to_lost=changes("won", "lost"), lost_to_won=changes("lost", "won"),
                                 mean_seconds=mean("ticks", 60), mean_hp=mean("hp"),
                                 mean_core=mean("core") if sector == 2 else ""))
    return rows


def assess(args):
    if not 1 <= args.count <= 512 or not 0 <= args.first_seed <= 2147483136:
        raise ValueError("invalid count or first seed")
    initial = (args.run if args.run else ROOT/"docs/tactics") / "initial.policy"
    final = (args.run if args.run else ROOT/"assets/relay07/front/policies") / "squad.policy"
    args.output.mkdir(parents=True, exist_ok=False)
    def bench(path):
        return invoke(args.exe, "--tactics-bench", args.count, args.first_seed, path)
    rows = bench(final)
    by_mode = verify(rows, args.count, args.first_seed)
    save(args.output, "paired.csv", rows)
    initial_rows = bench(initial)
    control = verify(initial_rows, args.count, args.first_seed)
    if control["classic"] != by_mode["classic"]:
        raise ValueError("baseline drifted across runs")
    by_mode["initial"] = control["hybrid"]
    save(args.output, "initial.csv", list(control["hybrid"].values()))
    summary = summarize(by_mode)
    save(args.output, "summary.csv", summary)
    for r in summary:
        if r["sector"] == "all" and r["pilot"] == "all":
            print(r)
    examples = []
    for i, mode in enumerate(MODES, 1):
        log = invoke(args.exe, "--tactics-log", 2, 1, i, args.first_seed, final)
        result = by_mode[mode][args.first_seed, "cadet", 2]
        if len(log) != int(result["samples"]) or any(int(r["tick"]) != j*24 for j, r in enumerate(log)):
            raise ValueError("irregular decision cadence")
        examples.extend(dict(mode=mode, **r) for r in log)
    save(args.output, "orders.csv", examples)


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--exe", type=Path, default=DEFAULT)
    p.add_argument("--run", type=Path, help="folder containing initial.policy and squad.policy")
    p.add_argument("--output", type=Path, required=True)
    p.add_argument("--count", type=int, default=128)
    p.add_argument("--first-seed", type=int, default=7300000)
    assess(p.parse_args())
