#!/usr/bin/env python3
"""Read paired first-answer trials and separate read/validate-only proxies."""
from collections import defaultdict
import csv
from statistics import median
import sys

A, B = "AVX2", "AVX512F+VL"
RAW = [(isa, name) for isa in (A, B)
       for name in ("raw", "raw-pf", "raw512", "raw1024", "partial")]
RAW += [(A, "pairs"), (A, "pairs-pf"), (B, "raw8x16"), (B, "raw8x64")]
DUAL, S8, OLD = (B, "dual16"), (B, "stream8"), (B, "window")
PROXY = (B, "check8")
CHECKS = (PROXY, (B, "check1"))
CANDIDATES = (DUAL, S8, OLD, (A, "window"), (B, "mask3-512"), (B, "min3-512"))
ALL = set(RAW).union(CHECKS, CANDIDATES)


def load(paths):
    trials = defaultdict(dict)
    for path in paths:
        with open(path, newline="", encoding="utf-8") as stream:
            for r in csv.DictReader(stream):
                method = r["isa"], r["method"]
                n = int(r["n"])
                trial = trials[n, r["distribution"], int(r["seed"]), int(r["trial"])]
                if (method in trial or int(r["slot"]) != len(trial) or int(r["warm_queries"]) != 16 or
                        min(float(r["total_ns"]), float(r["warm_ns"])) <= 0):
                    raise ValueError("invalid paired trial")
                if method in CHECKS:
                    if int(r["id"]) != 2**32 - 1 or int(r["d2"]) != 2**63 - 1:
                        raise ValueError("invalid traffic proxy sentinel")
                elif not 0 <= int(r["id"]) < n:
                    raise ValueError("missing nearest-neighbor result")
                if method in (DUAL, S8, OLD) and not 0 < int(r["full_distances"]) <= n:
                    raise ValueError("invalid distance count")
                trial[method] = r
    result = defaultdict(lambda: defaultdict(list))
    groups = defaultdict(set)
    for (n, law, seed, rep), trial in trials.items():
        if (set(trial) != ALL or
                len({(r["id"], r["d2"]) for k, r in trial.items() if k not in CHECKS}) != 1 or
                trial[DUAL]["updates"] != trial[S8]["updates"] or
                int(trial[DUAL]["full_distances"]) < int(trial[S8]["full_distances"])):
            raise ValueError("kernel set, first answers, or widening invariant mismatch")
        result[n, law][seed].append(trial)
        groups[n, law, seed].add(rep)
    if any(g != set(range(len(g))) for g in groups.values()) or len({len(g) for g in groups.values()}) != 1:
        raise ValueError("missing round(s)")
    if any({law for m, law, s in groups if m == n and s == seed}
           != {"uniform", "clustered", "skew"} for n, _, seed in groups):
        raise ValueError("missing distribution")
    return result


def value(trial, method, metric):
    row = trial[method]
    if metric == "q17":
        return float(row["total_ns"]) + 16 * float(row["warm_ns"])
    return float(row[metric])


def mid(group, method, metric="total_ns"):
    return median(value(t, method, metric) for t in group)


def control(group, metric="total_ns"):
    return min(mid(group, k, metric) for k in RAW)


def speed(group, method, metric="total_ns"):
    return control(group, metric) / mid(group, method, metric)


def interval(group, method):
    # Interpolate between *measured median totals* for 1 and 17 calls.
    # Only rank integral query counts inside that interval.
    def line(k):
        x, y = mid(group, k), mid(group, k, "q17")
        return [x + (i / 16) * (y - x) for i in range(17)]
    controls = [line(k) for k in RAW]
    wins = [i + 1 for i, t in enumerate(line(method)) if t < min(v[i] for v in controls)]
    if not wins:
        return "none"
    if len(wins) == 1:
        return str(wins[0])
    return f"{min(wins)}–{max(wins)}"


def report(data):
    print("| N | law | best raw µs | check8 µs | stream8 µs | Dual16 µs | stream8 × | Dual16 × |")
    print("|--:|:--|--:|--:|--:|--:|--:|--:|")
    for (n, law), seeds in sorted(data.items()):
        groups = list(seeds.values())
        def us(k):
            return median(mid(g, k) for g in groups) / 1000
        def ratio(k):
            x = [speed(g, k) for g in groups]
            return f"{median(x):.3f} [{min(x):.3f}, {max(x):.3f}]"
        raw = median(control(g) for g in groups) / 1000
        print(f"| {n} | {law} | {raw:.2f} | {us(PROXY):.2f} | {us(S8):.2f} | {us(DUAL):.2f} | "
              f"{ratio(S8)} | {ratio(DUAL)} |")
    print()
    print("| N | law | check8 GB/s | needed for 2× GB/s | stream8/check8 | Dual16/check8 | "
          "stream8 full | Dual16 full | max Dual16 |")
    print("|--:|:--|--:|--:|--:|--:|--:|--:|--:|")
    for (n, law), seeds in sorted(data.items()):
        groups = list(seeds.values())
        def relative(k):
            return median(mid(g, k) / mid(g, PROXY) for g in groups)
        def count(k):
            return median(mid(g, k, "full_distances") for g in groups)
        high = max(int(t[DUAL]["full_distances"]) for g in groups for t in g)
        traffic = median(12 * n / mid(g, PROXY) for g in groups)
        target = median(24 * n / control(g) for g in groups)
        print(f"| {n} | {law} | {traffic:.2f} | {target:.2f} | {relative(S8):.3f} | "
              f"{relative(DUAL):.3f} | {count(S8):.0f} | {count(DUAL):.0f} | {high} |")
    print()
    print("| N | law | seed | best first raw | stream8 × (1 / 17) | Dual16 × (1 / 17) | "
          "stream8 interval | Dual16 interval |")
    print("|--:|:--|--:|:--|--:|--:|:--|:--|")
    for (n, law), seeds in sorted(data.items()):
        for seed, g in sorted(seeds.items()):
            def pair(k):
                return f"{speed(g,k):.3f} / {speed(g,k,'q17'):.3f}"
            isa, name = min(RAW, key=lambda k: mid(g, k))
            print(f"| {n} | {law} | {seed} | {isa}/{name} | {pair(S8)} | {pair(DUAL)} | "
                  f"{interval(g,S8)} | {interval(g,DUAL)} |")


if __name__ == "__main__":
    report(load(sys.argv[1:]))
