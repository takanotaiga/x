#!/usr/bin/env python3
"""Paired first answers on one binary32-column host/ISA at a time."""
import csv
from collections import defaultdict
from statistics import median
import sys

LAWS = ("uniform", "clustered", "skew")
FULL = ("full", "simd", "simd512", "simd2048")
BASE = FULL + ("partial", "cube", "cube512", "cube2048")
OTHER = BASE + ("gate0", "gate2048")
SEEDS = (438523, 279821, 713867)
SIZES = (262144, 1000003)


def load(paths, campaign):
    data = defaultdict(lambda: defaultdict(dict))
    isas = set()
    for path in paths:
        with open(path, newline="", encoding="utf-8") as stream:
            for r in csv.DictReader(stream):
                n, s, rep, slot = (int(r[k]) for k in ("n", "seed", "trial", "slot"))
                m, law = r["method"], r["distribution"]
                g = data[n, law, s][rep]
                isas.add(r["isa"])
                h = r["d2_hex"]
                e, c, d = (int(r[k]) for k in ("estimates", "ambiguous", "dyadics"))
                if (m in g or slot != len(g) or law not in LAWS or int(r["total_ns"]) <= 0
                        or not 0 <= int(r["id"]) < n or not 0 < e <= n or not 0 <= c < e
                        or not 1 <= d <= n or m in FULL and e != n
                        or len(h) != 144 or not 0 <= int(h, 16) < 2**558):
                    raise ValueError(f"invalid trial: {path} at {m} slot {slot}")
                g[m] = r
    if len(isas) != 1 or not isas <= {"AVX512", "AVX2", "portable"}:
        raise ValueError("one ISA per report")
    isa = next(iter(isas))
    methods = {"gate", "full", "partial"} if isa == "portable" else set(OTHER) | {"gate"}
    if campaign:
        required = {(n, law, seed) for n in SIZES for law in LAWS for seed in SEEDS}
        if set(data) != required or isa == "portable":
            raise ValueError("expected all 18 native groups")
    for (n, law, s), trials in data.items():
        if (set(trials) != set(range(7 if campaign else len(trials))) or
                not all((n, d, s) in data for d in LAWS)):
            raise ValueError("missing trial or distribution")
        for trial in trials.values():
            answers = {(r["id"], r["d2_hex"], r["naive32_id"], r["naive64_id"])
                       for r in trial.values()}
            if len(answers) != 1 or set(trial) != methods:
                raise ValueError("answer or method mismatch")
    return isa, methods, data


def report(isa, methods, data):
    controls = set(BASE) & methods
    all_others = methods - {"gate"}
    trials = [t for groups in data.values() for t in groups.values()]
    print(f"{isa}, {len(trials)} paired first-answer trials. Ratios >1 favor gate.")
    print()
    print("| N | law | seed | gate µs | best direct | full × | direct × | all others × | "
          "paired direct wins | median estimates |")
    print("|--:|:--|--:|--:|:--|--:|--:|--:|--:|--:|")
    for (n, law, s), reps in sorted(data.items()):
        def mid(m, key="total_ns"):
            return median(int(t[m][key]) for t in reps.values())
        best = min(sorted(controls), key=mid)
        gate = mid("gate")
        full = min(mid(k) for k in set(FULL) & methods)
        closest = min(mid(k) for k in all_others)
        wins = sum(int(t["gate"]["total_ns"]) < min(int(t[k]["total_ns"]) for k in controls)
                   for t in reps.values())
        print(f"| {n} | {law} | {s} | {gate/1000:.2f} | {best} | {full/gate:.3f} | "
              f"{mid(best)/gate:.3f} | {closest/gate:.3f} | {wins}/{len(reps)} | "
              f"{mid('gate','estimates'):g} |")
    print()
    print("| method | estimates | ambiguous comparisons | fraction of estimates | "
          "queries with ambiguity | dyadic distances incl. final |")
    print("|:--|--:|--:|--:|--:|--:|")
    for m in sorted(methods):
        def total(field):
            return sum(int(t[m][field]) for t in trials)
        e, a, d = map(total, ("estimates", "ambiguous", "dyadics"))
        affected = sum(int(t[m]["ambiguous"]) > 0 for t in trials)
        print(f"| {m} | {e} | {a} | {a/e:.8%} | {affected}/{len(trials)} | {d} |")
    print()
    for k in ("naive32_id", "naive64_id"):
        mismatch = sum(t["gate"][k] != t["gate"]["id"] for t in trials)
        print(f"{k} wrong IDs: {mismatch}/{len(trials)} (illustration only, not scored).")


if __name__ == "__main__":
    campaign = sys.argv[1:2] == ["--campaign"]
    report(*load(sys.argv[2 if campaign else 1:], campaign))
