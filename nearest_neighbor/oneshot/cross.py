#!/usr/bin/env python3
"""Interleave AVX2 / AVX-512 on one host. Score fixed candidates, no tuning."""
import argparse
import csv
from collections import defaultdict
import math
import os
from pathlib import Path
import statistics as st
import subprocess

A, B = "AVX2", "AVX512F+VL"
SIZES = (262144, 1000003)
LAWS = ("uniform", "clustered", "skew")
SEEDS = (146527, 838357, 472891)
ROUNDS = 11
CANDIDATES = ((B, "window"), (A, "window"), (B, "mask3-512"), (B, "min3-512"))
RAW = [(isa, name) for isa in (A, B)
       for name in ("raw", "raw-pf", "raw512", "raw1024", "partial")]
RAW.extend([(A, "pairs"), (A, "pairs-pf")])
KERNELS = set(CANDIDATES).union(RAW)


def host():
    cpu = "unknown"
    for line in Path("/proc/cpuinfo").read_text().splitlines():
        if line.startswith("model name"):
            cpu = line.split(":", 1)[-1].strip()
            break
    compiler = subprocess.check_output(["g++", "--version"], text=True).splitlines()[0]
    return f"{cpu}; CPUs {sorted(os.sched_getaffinity(0))}; {compiler}"


def load(path, n, seed):
    trials = defaultdict(dict)
    with path.open(encoding="utf-8", newline="") as stream:
        for row in csv.DictReader(stream):
            law, rep = row["distribution"], int(row["trial"])
            k = row["isa"], row["method"]
            trial = trials[law, rep]
            if (int(row["n"]) != n or int(row["seed"]) != seed or k in trial or
                    law not in LAWS or not 0 <= rep < ROUNDS or int(row["slot"]) != len(trial) or
                    int(row["warm_queries"]) != 16 or
                    any(not 0 < float(row[m]) < math.inf
                        for m in ("total_ns", "cpu_ns", "warm_ns", "warm_cpu_ns"))):
                raise ValueError(f"bad trial in {path}")
            trial[k] = row
    if len(trials) != ROUNDS * len(LAWS):
        raise ValueError(f"incomplete {path}")
    for trial in trials.values():
        if (set(trial) != KERNELS or
                len({(r["id"], r["d2"]) for r in trial.values()}) != 1):
            raise ValueError(f"inconsistent methods or answers in {path}")
    return {law: [trials[law, t] for t in range(ROUNDS)] for law in LAWS}


def median_time(group, method, metric="total_ns"):
    return st.median(float(t[method][metric]) for t in group)


def best(group, metric="total_ns", raw=RAW):
    return min(median_time(group, k, metric) for k in raw)


def report(model, data):
    name = "stream8" if CANDIDATES[0][1] == "stream8" else "window512"
    extra = "window512 × | " if name == "stream8" else ""
    columns = 4 + len(CANDIDATES)
    lines = [f"# One-shot cross-ISA: {model}", "",
             "First answer, wall clock, median of per-seed µs or ratios. "
             "Ratios >1 favor the indicated candidate. "
             f"Best direct is independently the lowest of {len(RAW)} control medians on each seed.",
             "", f"| N | law | best AVX2 µs | best AVX-512 µs | {name} µs | "
             f"{name} × [range] | {extra}window2 × | mask3 × | min3 × | {name} wins |",
             "|---:|:--|" + "--:|" * columns]
    primary = CANDIDATES[0]
    for (n, law), groups in data.items():
        def ratio(k):
            return [best(g) / median_time(g, k) for g in groups]

        def us(isa):
            return st.median(best(g, raw=[k for k in RAW if k[0] == isa]) for g in groups) / 1000

        r = ratio(primary)
        us_main = st.median(median_time(g, primary) for g in groups) / 1000
        wins = sum(float(t[primary]["total_ns"]) < min(float(t[k]["total_ns"]) for k in RAW)
                   for group in groups for t in group)
        other = " | ".join(f"{st.median(ratio(k)):.3f}" for k in CANDIDATES[1:])
        lines.append(f"| {n} | {law} | {us(A):.2f} | {us(B):.2f} | {us_main:.2f} "
                     f"| {st.median(r):.3f} [{min(r):.3f}, {max(r):.3f}] | {other} | "
                     f"{wins}/{len(groups)*ROUNDS} |")
    lines.extend(["", f"Same fixed {name} against fastest control for each metric:", "",
                  "| N | law | first CPU × | repeated wall × | repeated CPU × |",
                  "|---:|:--|--:|--:|--:|"])
    for (n, law), groups in data.items():
        scores = [st.median(best(g, m) / median_time(g, primary, m) for g in groups)
                  for m in ("cpu_ns", "warm_ns", "warm_cpu_ns")]
        lines.append(f"| {n} | {law} | " + " | ".join(f"{x:.3f}" for x in scores) + " |")
    return "\n".join(lines) + "\n"


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("directory", type=Path)
    p.add_argument("--exe", type=Path)
    p.add_argument("--stream8", action="store_true", help="use the experimental eight-stream protocol")
    p.add_argument("--replay", action="store_true", help="read and verify existing CSV files")
    args = p.parse_args()
    global SEEDS, CANDIDATES, KERNELS
    if args.stream8:
        SEEDS = (316037, 262019, 998917)
        CANDIDATES = ((B, "stream8"),) + CANDIDATES
        RAW.extend([(B, "raw8x16"), (B, "raw8x64")])
        KERNELS = set(CANDIDATES).union(RAW)
    folder = args.directory
    exe = (args.exe or Path("./cross8" if args.stream8 else "./cross")).resolve()
    if not args.replay:
        folder.mkdir(parents=True, exist_ok=True)
        if any(folder.iterdir()):
            raise SystemExit("choose an empty output directory")
        (folder / "host.txt").write_text(host() + "\n", encoding="utf-8")
    model = (folder / "host.txt").read_text(encoding="utf-8").strip()
    data = defaultdict(list)
    for seed in SEEDS:
        for n in SIZES:
            path = folder / f"n{n}_s{seed}.csv"
            if not args.replay:
                with path.open("x", encoding="utf-8") as stream:
                    subprocess.run([str(exe), str(n), str(ROUNDS), str(seed)],
                                   check=True, stdout=stream)
            for law, group in load(path, n, seed).items():
                data[n, law].append(group)
    result = report(model, data)
    print(result, end="")
    if not args.replay:
        (folder / "summary.md").write_text(result, encoding="utf-8")


if __name__ == "__main__":
    main()
