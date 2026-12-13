#!/usr/bin/env python3
"""Paired first answers on one trusted-finite native-column host/ISA at a time."""
import csv
from collections import defaultdict
from statistics import median
import sys

LAWS = ("uniform", "clustered", "skew")
FULL = ("full", "simd", "simd512", "simd2048")
STAGES = ("slab", "slab2048", "two", "adaptive")
BASE = FULL + ("partial", "cube", "cube512", "cube2048") + STAGES
OTHER = BASE + ("fixed", "branched")
SEEDS = (305711, 681893, 817049)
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
                a, b, v, w = (int(r[k]) for k in ("primary_axis", "secondary_axis", "second", "third"))
                if (m in g or slot != len(g) or law not in LAWS or int(r["total_ns"]) <= 0
                        or not 0 <= int(r["id"]) < n or not 0 < e <= n or not 0 <= c < e
                        or not 1 <= d <= n or m in FULL and e != n
                        or not {a, b} <= {0, 1, 2} or a == b or not e <= w <= v <= n
                        or m in FULL + ("cube", "cube512", "cube2048") and w != n
                        or len(h) != 144 or not 0 <= int(h, 16) < 2**558):
                    raise ValueError(f"invalid trial: {path} at {m} slot {slot}")
                g[m] = r
    if len(isas) != 1 or not isas <= {"AVX512", "AVX2", "portable"}:
        raise ValueError("one ISA per report")
    isa = next(iter(isas))
    methods = set(OTHER) | {"rivet"}
    if isa == "portable":
        methods = set(STAGES) | {"rivet", "full", "partial", "fixed", "branched"}
    if campaign:
        required = {(n, law, seed) for n in SIZES for law in LAWS for seed in SEEDS}
        if set(data) != required or isa == "portable":
            raise ValueError("expected all 18 native groups")
    for (n, law, s), trials in data.items():
        if (set(trials) != set(range(7 if campaign else len(trials))) or
                not all((n, d, s) in data for d in LAWS)):
            raise ValueError("missing trial or distribution")
        for trial in trials.values():
            answers = {(r["id"], r["d2_hex"])
                       for r in trial.values()}
            if len(answers) != 1 or set(trial) != methods:
                raise ValueError("answer or method mismatch")
    return isa, methods, data


def report(isa, methods, data):
    controls = set(BASE) & methods
    all_others = methods - {"rivet"}
    trials = [t for groups in data.values() for t in groups.values()]
    print(f"{isa}, {len(trials)} paired trusted-finite native-column trials. Ratios >1 favor rivet.")
    print()
    print("| N | law | seed | rivet µs | best direct | full × | direct × | fixed × | "
          "branched × | all others × | wins direct / all | second | third |")
    print("|--:|:--|--:|--:|:--|--:|--:|--:|--:|--:|--:|--:|--:|")
    for (n, law, s), reps in sorted(data.items()):
        def mid(m, key="total_ns"):
            return median(int(t[m][key]) for t in reps.values())
        best = min(sorted(controls), key=mid)
        rivet = mid("rivet")
        full = min(mid(k) for k in set(FULL) & methods)
        closest = min(mid(k) for k in all_others)
        def wins(others):
            return sum(int(t["rivet"]["total_ns"]) < min(int(t[k]["total_ns"]) for k in others)
                       for t in reps.values())
        print(f"| {n} | {law} | {s} | {rivet/1000:.2f} | {best} | {full/rivet:.3f} | "
              f"{mid(best)/rivet:.3f} | {mid('fixed')/rivet:.3f} | {mid('branched')/rivet:.3f} | "
              f"{closest/rivet:.3f} | {wins(controls)}/{len(reps)} / {wins(all_others)}/{len(reps)} | "
              f"{mid('rivet','second'):g} | {mid('rivet','third'):g} |")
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


if __name__ == "__main__":
    campaign = sys.argv[1:2] == ["--campaign"]
    report(*load(sys.argv[2 if campaign else 1:], campaign))
