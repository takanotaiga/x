#!/usr/bin/env python3
"""Check one host's paired raw-shard trials; never combine host/ISA regimes."""
import csv
from collections import defaultdict
from statistics import median
import sys

A, B = "AVX2", "AVX512F+VL"
NAMES = ("raw", "raw-pf", "raw512", "raw1024", "partial")
BASE = {(A, name) for name in (*NAMES, "pairs", "pairs-pf")}
EXTRA = {(B, name) for name in (*NAMES, "raw8x16", "raw8x64")}
STRIPES = {(A, "window")}
MORE = {(B, name) for name in ("window", "min3-512", "mask3-512", "stream8")}
LAWS = {"uniform", "skew", "clustered"}


def load(paths):
    groups = defaultdict(lambda: defaultdict(dict))
    answers, cost = {}, {}
    isa = set()
    for path in paths:
        with open(path, newline="", encoding="utf-8") as stream:
            for r in csv.DictReader(stream):
                p, n, s, t, w = (int(r[k]) for k in ("budget", "n", "seed", "trial", "threads"))
                law, mode = r["distribution"], r["mode"]
                g = p, mode, n, law, s
                samples = groups[g][t]
                k = w, r["isa"], r["method"]
                isa.add(k[1])
                ans = int(r["d2"]), int(r["id"])
                pair = n, law, s, t
                charge = int(r["pool_setup_ns"]), int(r["pool_teardown_ns"])
                if (n < 1 or not 2 <= p <= 64 or law not in LAWS or mode not in ("launch", "pool")
                        or k in samples or int(r["slot"]) != len(samples)
                        or int(r["total_ns"]) <= 0 or not 0 <= ans[1] < n
                        or answers.setdefault(pair, ans) != ans or cost.setdefault(g, charge) != charge
                        or (charge != (0, 0) if mode == "launch" else min(charge) <= 0)):
                    raise ValueError(f"invalid row: {path}, {g}, {t}, {k}")
                samples[k] = r
    if isa not in ({A}, {A, B}):
        raise ValueError("expected either AVX2 only or both widths")
    raw = BASE | EXTRA if B in isa else BASE
    primary = (B, "stream8") if B in isa else (A, "window")
    expected = raw | STRIPES | (MORE if B in isa else set())
    for (p, mode, n, law, s), trials in groups.items():
        if set(trials) != set(range(len(trials))):
            raise ValueError("noncontiguous trial sequence")
        if not all((p, mode, n, d, s) in groups for d in LAWS):
            raise ValueError("missing law")
        for rows in trials.values():
            if set(rows) != {(w, *k) for w in (1, p) for k in expected}:
                raise ValueError("missing paired method")
            for w in (1, p):
                if not 0 < int(rows[w, *primary]["full_distances"]) <= n:
                    raise ValueError("incorrect work counter")
    if len({len(t) for t in groups.values()}) != 1:
        raise ValueError("inconsistent trial count")
    return groups, cost, sorted(raw), primary, sorted(expected)


def report(groups, cost, raw, primary, expected):
    print(f"Candidate: {primary[0]}/{primary[1]}. Same-budget direct controls: {len(raw)}. "
          f"Rounds per group: {len(next(iter(groups.values())))}. Ratios >1 favor candidate.")
    print()
    print("| P | mode | N | law | seed | best direct P | direct P µs | target P µs | "
          "direct P × | direct 1 × | self 1 × | best other P × | wins | full 1/P | pool setup/stop µs |")
    print("|--:|:--|--:|:--|--:|:--|--:|--:|--:|--:|--:|--:|--:|--:|--:|")
    for g, trials in sorted(groups.items()):
        p, mode, n, law, seed = g

        def mid(w, k, field="total_ns"):
            return median(int(r[w, *k][field]) for r in trials.values())

        target = mid(p, primary)
        best = min(raw, key=lambda k: mid(p, k))
        direct = mid(p, best)
        direct1 = min(mid(1, k) for k in raw)
        other = min(mid(p, k) for k in expected if k != primary)
        wins = sum(int(r[p, *primary]["total_ns"]) < min(int(r[p, *k]["total_ns"]) for k in raw)
                   for r in trials.values())
        setup, tear = cost[g]
        once = f"{setup / 1000:.2f}/{tear / 1000:.2f}" if mode == "pool" else "included"
        counts = "/".join(f"{mid(w, primary, 'full_distances'):.0f}" for w in (1, p))
        print(f"| {p} | {mode} | {n} | {law} | {seed} | {best[0]}/{best[1]} | "
              f"{direct / 1000:.2f} | {target / 1000:.2f} | {direct / target:.3f} | "
              f"{direct1 / target:.3f} | {mid(1, primary) / target:.3f} | {other / target:.3f} | "
              f"{wins}/{len(trials)} | {counts} | {once} |")


if __name__ == "__main__":
    campaign = sys.argv[1:2] == ["--campaign"]
    data = load(sys.argv[2 if campaign else 1:])
    if campaign:
        groups = data[0]
        budgets = {g[0] for g in groups}
        expected = {(p, mode, n, law, seed) for p in budgets for mode in ("launch", "pool")
                    for n in (262144, 1000003) for law in LAWS for seed in (678983, 924181, 415843)}
        if (len(budgets) != 1 or not budgets <= {2, 4} or set(groups) != expected
                or any(len(g) != 7 for g in groups.values())):
            raise ValueError("expected all 36 groups and 7 trials on one host/budget")
    report(*data)
