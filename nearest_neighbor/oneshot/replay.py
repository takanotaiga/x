#!/usr/bin/env python3
"""Compare the original and replayed 1,000,003-site skew seed 262019."""
import csv
import sys
from collections import defaultdict
from statistics import median
from diagnostic_report import ALL, RAW, CHECKS, DUAL, S8, PROXY, control, mid

COMMON = ALL - set(CHECKS) - {DUAL}


def read(path, extended):
    trials = defaultdict(dict)
    with open(path, newline="", encoding="utf-8") as stream:
        for r in csv.DictReader(stream):
            g = trials[r["distribution"], int(r["trial"])]
            k = r["isa"], r["method"]
            if (int(r["n"]) != 1000003 or int(r["seed"]) != 262019 or
                    k in g or int(r["slot"]) != len(g)):
                raise ValueError(f"bad replay: {path}")
            g[k] = r
    expected = ALL if extended else COMMON
    if len(trials) != 33 or any(set(g) != expected for g in trials.values()):
        raise ValueError(f"incomplete campaign: {path}")
    return trials


def report(files):
    groups = [read(p, i == 2) for i, p in enumerate(files)]
    for law in ("uniform", "clustered", "skew"):
        for trial in range(11):
            answers = {(g[law, trial][m]["d2"], g[law, trial][m]["id"])
                       for g in groups for m in COMMON}
            if len(answers) != 1:
                raise ValueError("different input or wrong answer")
    print("| 1M skew, seed 262019 | fastest direct | raw µs | stream8 µs | raw/stream8 × | check8 µs |")
    print("|:--|:--|--:|--:|--:|--:|")
    for label, group in zip(("historical", "unchanged replay", "diagnostic replay"), groups):
        trials = [group["skew", i] for i in range(11)]
        isa, name = min(RAW, key=lambda k: mid(trials, k))
        baseline, stripe = control(trials), mid(trials, S8)
        proxy = f"{mid(trials, PROXY)/1e3:.2f}" if PROXY in trials[0] else "n/a"
        print(f"| {label} | {isa}/{name} | {baseline/1e3:.2f} | {stripe/1e3:.2f} | "
              f"{baseline/stripe:.3f} | {proxy} |")
    trials = [groups[2]["skew", i] for i in range(11)]
    print()
    for m in (S8, DUAL):
        counts = [int(t[m]["full_distances"]) for t in trials]
        print(f"{m[1]} replay full distances: {median(counts):.0f} "
              f"[{min(counts)}, {max(counts)}].")


if __name__ == "__main__":
    if len(sys.argv) != 4:
        raise SystemExit("usage: replay.py historical.csv original-driver.csv diagnostic-driver.csv")
    report(sys.argv[1:])
