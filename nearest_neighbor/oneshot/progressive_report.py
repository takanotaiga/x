#!/usr/bin/env python3
"""Audit progressive raw-to-answer latency from the benchmark CSV files."""
import csv
import sys
import statistics as st
from collections import defaultdict

STOPS = (1, 8, 32, 33, 64, 256, 1024, 16384)
KD = ("kd32", "kd64", "kd128", "kd256")
GRID = ("flat", "facet")
LONG = KD + GRID + ("online", "online-batch", "compact")
SHORT = ("raw256", "raw512", "window")


def check(files):
    trials = defaultdict(dict)
    isas = set()
    for path in files:
        with open(path, newline="", encoding="utf-8") as stream:
            for row in csv.DictReader(stream):
                key = (int(row["n"]), row["law"], int(row["seed"]), int(row["trial"]))
                isas.add(row["isa"])
                group = trials[key]
                method = row["method"]
                if method in group or int(row["slot"]) != len(group):
                    raise ValueError(f"bad order in {key}")
                t = int(row["setup_ns"])
                for k in STOPS:
                    field = row[f"q{k}_ns"]
                    if method not in LONG and k > 64:
                        if field:
                            raise ValueError("unexpected timing")
                    elif int(field) < t:
                        raise ValueError(f"cumulative elapsed time decreased in {key}")
                    else:
                        t = int(field)
                group[method] = row
    if len(isas) != 1:
        raise ValueError("provide one ISA and one host per report")
    methods = set(LONG + SHORT)
    if "AVX2" in isas:
        methods.add("pairs")
    runs = defaultdict(lambda: defaultdict(list))
    for (n, law, seed, rep), trial in trials.items():
        if set(trial) != methods or len({(row["id"], row["d2"]) for row in trial.values()}) != 1:
            raise ValueError(f"incomplete or inconsistent {n}, {law}, {seed}, {rep}")
        runs[n, law][seed].append(trial)
    return runs


def report(runs):
    print("| n | law | eager build ms | best k-d | best grid | MiB | first µs | "
          "promotion ms | online total ms | batch total ms | k-d/online × | grid/online × |")
    print("|--:|:--|--:|--:|--:|--:|--:|--:|--:|--:|--:|--:|")
    for n, law in sorted(runs):
        rows = []
        for group in runs[n, law].values():
            def time(k, metric="q16384_ns"):
                return st.median(int(t[k][metric]) for t in group)

            def family(names, metric="q16384_ns"):
                return min(time(k, metric) for k in names)

            promotion = st.median(int(t["online"]["q33_ns"])-int(t["online"]["q32_ns"])
                                  for t in group)
            online = time("online")
            rows.append((time("compact", "setup_ns") / 1e6, family(KD, "setup_ns") / 1e6,
                         family(GRID, "setup_ns") / 1e6, time("compact", "bytes") / 2**20,
                         time("online", "q1_ns") / 1e3, promotion / 1e6, online / 1e6,
                         time("online-batch") / 1e6, family(KD) / online, family(GRID) / online))
        print(f"| {n} | {law} | " + " | ".join(f"{st.median(v):.3f}" for v in zip(*rows)) + " |")
    print()
    print("Median [seed range] for eager compact and the online API:")
    print()
    print("| n | law | k-d/compact build | grid/compact build | "
          "grid/compact total | k-d/online total | grid/online total |")
    print("|--:|:--|--:|--:|--:|--:|--:|")
    for n, law in sorted(runs):
        values = []
        for group in runs[n, law].values():
            def t(method, field):
                return st.median(int(row[method][field]) for row in group)

            def ratio(family, name="compact", field="q16384_ns"):
                return min(t(m, field) for m in family) / t(name, field)

            values.append((ratio(KD, field="setup_ns"), ratio(GRID, field="setup_ns"),
                           ratio(GRID), ratio(KD, "online"), ratio(GRID, "online")))
        fields = [f"{st.median(v):.3f} [{min(v):.3f}, {max(v):.3f}]" for v in zip(*values)]
        print(f"| {n} | {law} | " + " | ".join(fields) + " |")
    print()
    print("Best measured baseline / online wall time at each cumulative query count:")
    print()
    print("| n | law | " + " | ".join(str(k) for k in STOPS) + " |")
    print("|--:|:--|" + "--:|" * len(STOPS))
    for n, law in sorted(runs):
        ratios = []
        for k in STOPS:
            seeds = []
            for group in runs[n, law].values():
                def time(m):
                    return st.median(int(t[m][f"q{k}_ns"]) for t in group)
                controls = list(KD + GRID)
                if k <= 64:
                    controls.extend(k for k in ("raw256", "raw512", "pairs") if k in group[0])
                seeds.append(min(time(c) for c in controls) / time("online"))
            ratios.append(st.median(seeds))
        print(f"| {n} | {law} | " + " | ".join(f"{v:.3f}" for v in ratios) + " |")


if __name__ == "__main__":
    report(check(sys.argv[1:]))
