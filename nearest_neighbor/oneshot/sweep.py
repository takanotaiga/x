#!/usr/bin/env python3
"""One CPU per invocation. Lock one AVX-512 schedule before any hold-out run."""
import argparse
import csv
import math
from collections import defaultdict
from pathlib import Path
import statistics as st
import subprocess


RAW = ("raw", "raw-pf", "raw512", "raw1024", "partial")
VARIANTS = ("window", "mask3-512", "mask4-512", "mask4-1024",
            "min3-512", "min4-256", "min4-512", "min4-1024")
SIZES = (262144, 1000003)
LAWS = ("uniform", "clustered", "skew")
DEV = 7907
HELD = (684137, 953143, 731159)
ROUNDS = 11


def cpu_model():
    info = Path("/proc/cpuinfo")
    if info.exists():
        for line in info.read_text().splitlines():
            if line.startswith("model name"):
                return line.split(":", 1)[-1].strip()
    return "unknown"


def measure(folder, exe, seed, replay):
    groups = {}
    for n in SIZES:
        path = folder / f"n{n}_s{seed}.csv"
        if not replay:
            with path.open("x", encoding="utf-8") as stream:
                subprocess.run([str(exe), str(n), str(ROUNDS), str(seed), "all", "raw"],
                               check=True, stdout=stream)
        methods = defaultdict(dict)
        with path.open(newline="", encoding="utf-8") as stream:
            for row in csv.DictReader(stream):
                key = (row["distribution"], int(row["trial"]))
                name = row["method"]
                if (int(row["n"]) != n or int(row["seed"]) != seed or
                        row["isa"] != "AVX512F+VL" or float(row["build_ns"]) != 0 or
                        name in methods[key]):
                    raise ValueError(f"bad trial in {path}")
                methods[key][name] = row
        if len(methods) != ROUNDS * len(LAWS):
            raise ValueError(f"incomplete {path}")
        for law in LAWS:
            trials = [methods[(law, i)] for i in range(ROUNDS)]
            for values in trials:
                if (set(values) != set(RAW + VARIANTS) or
                        len({(r["id"], r["d2"]) for r in values.values()}) != 1):
                    raise ValueError(f"wrong methods or answers in {path}")
            groups[(n, law)] = trials
    return groups


def score(trials, name, metric="total_ns"):
    def time(method):
        return st.median(float(t[method][metric]) for t in trials)
    return min(map(time, RAW)) / time(name)


def select(groups):
    def objective(name):
        ratios = [score(trials, name) for trials in groups.values()]
        return min(ratios), st.geometric_mean(ratios)
    return max(VARIANTS, key=objective)


def report(folder, model, choice, held):
    lines = [f"# AVX-512F+VL: {model}", "",
             f"One schedule locked before hold-out: `{choice}`. "
             f"Development seed {DEV}; hold-out seeds {', '.join(map(str, HELD))}.",
             "", "Ratios are fastest raw / named schedule. "
             "First result measures wall time on a cache-conditioned raw vector.",
             "", "| N | law | window × | locked × [seed range] | CPU × | warm × | wins / trials |",
             "|---:|:--|--:|:--|--:|--:|--:|"]
    for key in held[0]:
        groups = [s[key] for s in held]
        locked = [score(t, choice) for t in groups]
        fixed = st.median(score(t, "window") for t in groups)
        cpu = st.median(score(t, choice, "cpu_ns") for t in groups)
        warm = st.median(score(t, choice, "warm_ns") for t in groups)
        wins = sum(float(t[choice]["total_ns"]) < min(float(t[m]["total_ns"]) for m in RAW)
                   for g in groups for t in g)
        lines.append(f"| {key[0]} | {key[1]} | {fixed:.3f} | {st.median(locked):.3f} "
                     f"[{min(locked):.3f}, {max(locked):.3f}] | {cpu:.3f} | {warm:.3f} "
                     f"| {wins}/{ROUNDS*len(HELD)} |")
    summary = "\n".join(lines) + "\n"
    print(summary, end="")
    return summary


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("directory", type=Path)
    p.add_argument("--exe", type=Path, default=Path("./sweep"))
    p.add_argument("--replay", action="store_true", help="verify existing CSVs, do not time anything")
    a = p.parse_args()
    folder, exe = a.directory, a.exe.resolve()
    if not a.replay:
        folder.mkdir(parents=True, exist_ok=True)
        if any(folder.iterdir()):
            raise SystemExit("choose an empty output directory")
        (folder / "cpu.txt").write_text(cpu_model() + "\n")
    model = (folder / "cpu.txt").read_text().strip()
    choice = select(measure(folder, exe, DEV, a.replay))
    lock = folder / "locked.txt"
    if a.replay:
        if lock.read_text().strip() != choice:
            raise ValueError("development winner differs from locked.txt")
    else:
        lock.write_text(choice + "\n")
    print(f"Locked schedule: {choice}", flush=True)
    held = [measure(folder, exe, seed, a.replay) for seed in HELD]
    summary = report(folder, model, choice, held)
    if not a.replay:
        (folder / "summary.md").write_text(summary, encoding="utf-8")


if __name__ == "__main__":
    main()
