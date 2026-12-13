#!/usr/bin/env python3
"""Summarize raw-to-answer runs without dropping slow trials."""
from collections import defaultdict
import argparse
import csv
from math import isfinite
from pathlib import Path
from statistics import median


def load(paths):
    runs = defaultdict(lambda: defaultdict(dict))
    for path in paths:
        with path.open(newline="", encoding="utf-8") as f:
            for row in csv.DictReader(f):
                key = (int(row["n"]), row["distribution"], row["isa"], int(row["seed"]))
                method, trial = row["method"], int(row["trial"])
                if trial in runs[key][method]:
                    raise ValueError(f"duplicate: {key}, {method}, {trial}")
                runs[key][method][trial] = row
    if not runs:
        raise ValueError("no records")
    return runs


def report(runs, metric):
    groups = defaultdict(list)
    for key, methods in sorted(runs.items()):
        ids = sorted(methods["window"])
        if not ids or any(sorted(x) != ids for x in methods.values()):
            raise ValueError(f"unpaired data: {key}")
        for i in ids:
            if len({(x[i]["d2"], x[i]["id"]) for x in methods.values()}) != 1:
                raise ValueError(f"mismatched answers: {key}")
        def value(name, column=metric):
            return median(float(x[column]) for x in methods[name].values())
        base = ["raw", "raw-pf", "partial"]
        if "pairs" in methods:
            base += ["pairs", "pairs-pf"]
        best = min(base, key=value)
        w = value("window")
        values = {"window": w, "best_raw": value(best), "ratio": value(best)/w,
                  "full": value("window", "full_distances"),
                  "wins": sum(float(methods["window"][i][metric]) <
                              min(float(methods[m][i][metric]) for m in base) for i in ids),
                  "rounds": len(ids)}
        for category in ["kd", "bvh", "grid"]:
            names = [m for m in methods if m.startswith(category)] if category != "grid" else [
                m for m in methods if m in ("flat8", "facet8")]
            values[category] = min(map(value, names), default=float("nan"))
        groups[key[:3]].append(values)
    print(f"{metric}: microseconds per answer; medians across seed medians")
    print("N law ISA seeds trials window raw raw/window [min,max] wins_vs_all_raw "
          "best_kd best_bvh best_grid exact")
    for key, rows in groups.items():
        def m(k):
            return median(x[k] for x in rows)
        def us(k):
            return f"{m(k)/1000:.3f}" if isfinite(m(k)) else "-"
        ratios = [x["ratio"] for x in rows]
        print(*key, len(rows), sum(x["rounds"] for x in rows), us("window"), us("best_raw"),
              f"{m('ratio'):.3f} [{min(ratios):.3f},{max(ratios):.3f}]",
              sum(x["wins"] for x in rows), us("kd"), us("bvh"), us("grid"), f"{m('full'):.0f}")


if __name__ == "__main__":
    arg = argparse.ArgumentParser(description=__doc__)
    arg.add_argument("files", nargs="*", type=Path,
                     default=sorted(Path(__file__).parent.glob("first-*.csv")))
    arg.add_argument("--metric", default="total_ns",
                     choices=["total_ns", "cpu_ns", "warm_ns", "warm_cpu_ns"])
    args = arg.parse_args()
    report(load(args.files), args.metric)
