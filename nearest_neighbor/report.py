#!/usr/bin/env python3
"""Summarize exact-1NN benchmark rows. The implementation itself is pure C++20."""
import argparse
import csv
import math
import statistics
from collections import defaultdict
from pathlib import Path


def read_results(paths):
    runs = defaultdict(dict)
    for path in paths:
        with path.open(newline="", encoding="utf-8") as f:
            for row in csv.DictReader(f):
                key = (int(row["n"]), row["distribution"], int(row["seed"]),
                       row["isa"], int(row["queries"]), int(row["repeats"]))
                if row["index"] in runs[key]:
                    raise ValueError(f"duplicate {key} {row['index']}")
                runs[key][row["index"]] = row
    if not runs:
        raise ValueError("no benchmark rows")
    return runs


def crossings(target, others, latency, build):
    # Queries needed for this configuration to beat all available kd build + query lines.
    q = 0
    for other in others:
        saved = float(other[latency]) - float(target[latency])
        extra = float(target[build]) - float(other[build])
        if saved <= 0:
            return math.inf  # no strictly faster steady-state guarantee
        q = max(q, math.ceil(extra * 1e6 / saved))
    return q


def summarize(runs, target, latency):
    build = "build_cpu_ms" if "_cpu_" in latency else "build_ms"
    groups = defaultdict(list)
    for key, by_name in sorted(runs.items()):
        n, dist, seed, isa, queries, repeats = key
        if len({r["hash"] for r in by_name.values()}) != 1:
            raise ValueError(f"hit hash mismatch {key}")
        kds = [by_name[f"kd{b}"] for b in (8, 16, 32, 64, 128, 256)]
        if "kd8-batch" in by_name:
            kds += [by_name[f"kd{b}-batch"] for b in (8, 16, 32, 64, 128, 256)]
        grids = [by_name["flat8"], by_name["facet8"]]
        def time(row):
            return float(row[latency])
        kd = min(kds, key=time)
        a = by_name[target]
        groups[(n, dist, isa, queries, repeats)].append({
            "kd": time(kd), "target": time(a), "ratio": time(kd) / time(a),
            "grid_ratio": min(map(time, grids)) / time(a),
            "build": float(a[build]), "kd_build": float(kd[build]),
            "mib": int(a["bytes"]) / 2**20, "kd_mib": int(kd["bytes"]) / 2**20,
            "kd_points": float(kd["points_q"]), "points": float(a["points_q"]),
            "miss": float(a["fallback"]) * 100,
            "amort": crossings(a, kds, latency, build) / 1e6,
        })
    print(f"target={target}, latency={latency}, build={build}; medians across seeds")
    print("N dist ISA Q reps seeds kd_ns target_ns kd/target [min,max] grid/target "
          "kd_ms target_ms kd_MiB target_MiB kd_pts target_pts fallback_pct break_even_Mq")
    for group, rows in groups.items():
        def m(k):
            return statistics.median(r[k] for r in rows)
        ratios = [r["ratio"] for r in rows]
        print(*group, len(rows), f"{m('kd'):.1f} {m('target'):.1f} {m('ratio'):.2f} "
              f"[{min(ratios):.2f},{max(ratios):.2f}] {m('grid_ratio'):.2f} "
              f"{m('kd_build'):.1f} {m('build'):.1f} {m('kd_mib'):.2f} {m('mib'):.2f} "
              f"{m('kd_points'):.1f} {m('points'):.1f} {m('miss'):.1f} {m('amort'):.2f}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("files", nargs="*", type=Path, default=[Path(__file__).with_name("results") / "bench.csv"])
    parser.add_argument("--target", default="atlas4-batch")
    parser.add_argument("--latency", default="warm_ns",
                        choices=["warm_ns", "evicted_ns", "warm_cpu_ns", "evicted_cpu_ns"])
    args = parser.parse_args()
    summarize(read_results(args.files), args.target, args.latency)
