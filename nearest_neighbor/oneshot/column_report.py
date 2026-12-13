#!/usr/bin/env python3
"""Check the column-native trial CSVs. Never combine hosts or CPU targets."""
import csv
from collections import defaultdict
from statistics import median
import sys

FULL = ("full", "full512", "full1024", "full2048")
CONTROLS = FULL + ("partial", "cube512", "cube1024", "slab", "slab-pf", "two", "adaptive")
OTHERS = CONTROLS + ("fixed", "branched")
ALL = OTHERS + ("rivet",)


def load(paths):
    trials = defaultdict(dict)
    for path in paths:
        with open(path, newline="", encoding="utf-8") as f:
            for row in csv.DictReader(f):
                n = int(row["n"])
                key = row["isa"], n, row["distribution"], int(row["seed"]), int(row["trial"])
                methods = trials[key]
                name = row["method"]
                if (name in methods or int(row["slot"]) != len(methods) or
                        int(row["warm_queries"]) != 16 or float(row["total_ns"]) <= 0):
                    raise ValueError(f"bad order or duplicate in {key}")
                if name == "rivet":
                    if not 0 < int(row["third_axis"]) <= int(row["second_axis"]) <= int(row["first_axis"]) == n:
                        raise ValueError("invalid work counters")
                methods[name] = row
    result = defaultdict(lambda: defaultdict(list))
    groups = defaultdict(set)
    for isa, n, law, seed, rep in trials:
        groups[isa, n, law, seed].add(rep)
    if len({len(g) for g in groups.values()}) != 1 or any(
            g != set(range(len(g))) for g in groups.values()):
        raise ValueError("missing or unequal paired rounds")
    if any({law for _, m, law, s in groups if m == n and s == seed}
           != {"uniform", "clustered", "skew"} for _, n, _, seed in groups):
        raise ValueError("missing distribution")
    if len({k[0] for k in trials}) != 1:
        raise ValueError("one ISA from one host at a time")
    for (isa, n, law, seed, trial), methods in trials.items():
        if (set(methods) != set(ALL) or
                len({(r["high"], r["low"], r["id"]) for r in methods.values()}) != 1):
            raise ValueError(f"incomplete trial or wrong first answer: {n} {law} {seed} {trial}")
        result[n, law][seed].append(methods)
    return result


def time(group, method="rivet", metric="total_ns"):
    return median(float(trial[method][metric]) for trial in group)


def ratio(group, methods, metric="total_ns"):
    return min(time(group, method, metric) for method in methods) / time(group, metric=metric)


def report(data):
    print("| N | law | Rivet µs | full × | controls × [range] | all others × [range] | "
          "controls beaten | all beaten |")
    print("|--:|:--|--:|--:|--:|--:|--:|--:|")
    for (n, law), seeds in sorted(data.items()):
        groups = list(seeds.values())

        def score(methods):
            out = [ratio(g, methods) for g in groups]
            return f"{median(out):.3f} [{min(out):.3f}, {max(out):.3f}]"

        def wins(methods):
            trials = [t for g in groups for t in g]
            count = sum(float(t["rivet"]["total_ns"]) < min(float(t[k]["total_ns"]) for k in methods)
                        for t in trials)
            return f"{count}/{len(trials)}"

        us = median(time(g) for g in groups) / 1000
        full = median(ratio(g, FULL) for g in groups)
        print(f"| {n} | {law} | {us:.2f} | {full:.3f} | {score(CONTROLS)} | "
              f"{score(OTHERS)} | {wins(CONTROLS)} | {wins(OTHERS)} |")
    print()
    print("| N | law | second-axis values | full distances | first CPU × | warm wall × | "
          "vs fixed × | vs branched × |")
    print("|--:|:--|--:|--:|--:|--:|--:|--:|")
    for (n, law), seeds in sorted(data.items()):
        groups = list(seeds.values())

        def work(metric):
            return median(time(g, metric=metric) for g in groups)

        def speed(metric="total_ns", methods=CONTROLS):
            return median(ratio(g, methods, metric) for g in groups)

        print(f"| {n} | {law} | {work('second_axis'):.0f} | {work('third_axis'):.0f} | "
              f"{speed('cpu_ns'):.3f} | {speed('warm_ns'):.3f} | "
              f"{speed(methods=('fixed',)):.3f} | {speed(methods=('branched',)):.3f} |")


if __name__ == "__main__":
    report(load(sys.argv[1:]))
