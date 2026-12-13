#!/usr/bin/env python3
"""No network access. Inspect a pinned local record or run a reviewed protocol."""
import argparse
import csv
import hashlib
import io
import json
import os
from pathlib import Path
import re
import subprocess
from time import perf_counter_ns

MD5 = "8825022bab02c2fb85b004ba31b6ba97"
CAP = 10 * 1024 * 1024
FAMILIES = ("heldout", "box", "exterior")
SEEDS = (482137, 625871, 906023)
DIRECT = {"full", "partial", "simd", "simd512", "simd2048", "cube", "cube512", "cube2048"}
METHODS = {
    "checked": ("gate", DIRECT, ("gate0", "gate2048")),
    "trusted": ("rivet", DIRECT | {"slab", "slab2048", "two", "adaptive"}, ("fixed", "branched")),
}
HASHES = ("source_sha256", "columns_sha256", "queries_sha256")


def require(ok, why):
    if not ok:
        raise SystemExit(why)


def summary(data, n):
    groups = {(family, seed, kind): {} for family in FAMILIES for seed in SEEDS for kind in METHODS}
    for r in csv.DictReader(io.StringIO(data)):
        kind, m = r["contract"], r["method"]
        group = groups[r["family"], int(r["seed"]), kind]
        require(m not in group and int(r["median_ns"]) > 0, "duplicate or bad median")
        e, a, d = (int(r[x]) for x in ("estimates", "ambiguous", "dyadics"))
        require(7 <= e <= 7*n and 0 <= a < e and 7 <= d <= 7*n, "bad search counters")
        if kind == "trusted":
            require(e <= int(r["third"]) <= int(r["second"]) <= n*7, "bad logical counts")
        group[m] = r
    output = [
        "Ratios >1 favor the fixed candidate; contracts are scored separately.",
        "Seven first answers per group. Wins are counts out of seven.",
        "",
        "| Family | Seed | Contract | Candidate | Median µs | Best direct | Direct × | "
        "Closest other | All × | Ablations × | Wins direct/all |",
        "|:--|--:|:--|:--|--:|:--|--:|:--|--:|:--|--:|",
    ]
    for (family, seed, kind), group in groups.items():
        target, direct, alternatives = METHODS[kind]
        require(set(group) == direct | set(alternatives) | {target}, "missing method")
        def wall(m):
            return int(group[m]["median_ns"])
        t = wall(target)
        control = min(sorted(direct), key=wall)
        other = min(sorted(set(group) - {target}), key=wall)
        a, b = (int(group[target][k]) for k in ("wins_direct", "wins_all"))
        require(0 <= b <= a <= 7, "bad win counters")
        ratios = ", ".join(f"{m} {wall(m)/t:.3f}" for m in alternatives)
        output.append(f"| {family} | {seed} | {kind} | {target} | {t/1000:.2f} | "
                      f"{control} | {wall(control)/t:.3f} | {other} | {wall(other)/t:.3f} | "
                      f"{ratios} | {a}/{b} |")
    return "\n".join(output) + "\n"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=["inspect", "record"])
    parser.add_argument("file", type=Path)
    parser.add_argument("out", type=Path, help="new directory for metadata or aggregates")
    parser.add_argument("--pins", type=Path, help="reviewed manifest from the inspection")
    parser.add_argument("--download-seconds", type=float, help="separately measured HTTPS acquisition")
    args = parser.parse_args()
    timed = args.action == "record"
    require(timed == bool(args.pins), "record requires --pins; inspect does not take --pins")
    require(not args.out.exists(), "output already exists")
    start = perf_counter_ns()
    with args.file.open("rb") as f:
        source = f.read(CAP + 1)
    read = perf_counter_ns()
    require(0 < len(source) <= CAP, "invalid source size")
    require(hashlib.md5(source, usedforsecurity=False).hexdigest() == MD5, "publisher MD5 mismatch")
    digest = hashlib.sha256(source).hexdigest()
    hashed = perf_counter_ns()
    cmd = ["./measured32", "--" + args.action, str(len(source)), digest]
    if timed:
        require(len(os.sched_getaffinity(0)) == 1, "select one available logical CPU with taskset")
        pins = json.loads(args.pins.read_text(encoding="utf-8"))
        require(all(re.fullmatch(r"[a-f0-9]{64}", pins[h]) for h in HASHES), "bad reviewed hashes")
        require(pins["source_sha256"] == digest and pins["bytes"] == len(source), "source mismatch")
        cmd += [pins["columns_sha256"], pins["queries_sha256"]]
    proc = subprocess.run(cmd, input=source, stdout=subprocess.PIPE, check=True)
    header, data = proc.stdout.decode("ascii").split("\n\n", 1)
    info = dict(line.split(" ", 1) for line in header.splitlines())
    info.update({"bytes": len(source), "source_sha256": digest, "publisher_md5": MD5,
                 "column_bytes": int(info["sites"])*12,
                 "vertices_xyz_bytes": int(info["rows"])*12,
                 "disk_read_ns": read-start, "file_hash_ns": hashed-read,
                 "acquisition_s": args.download_seconds if not timed else pins["acquisition_s"],
                 "affinity": sorted(os.sched_getaffinity(0)),
                 "recorder_sha256": hashlib.sha256(Path("measured32").read_bytes()).hexdigest()})
    require(int(info["sites"]) == int(info["rows"])-21 >= 30000, "invalid holdout size")
    require(all(re.fullmatch(r"[a-f0-9]{64}", info[h]) for h in HASHES), "invalid hash")
    if timed:
        require(all(info[k] == pins[k] for k in HASHES), "changed canonical inputs")
        report = summary(data, int(info["sites"]))
    else:
        require(not data, "no benchmark allowed in inspection")
    args.out.mkdir()
    manifest = json.dumps(info, indent=2, sort_keys=True) + "\n"
    (args.out / "manifest.json").write_text(manifest, encoding="utf-8")
    print(manifest, end="")
    if timed:
        (args.out / "aggregates.csv").write_text(data, encoding="utf-8")
        (args.out / "summary.md").write_text(report, encoding="utf-8")
        print(report, end="")


if __name__ == "__main__":
    main()
