#!/usr/bin/env python3
"""Verify synthetic OQP journals and fault handling; no external matrices."""
import argparse
import csv
import json
from pathlib import Path
import tempfile

import score
import shards
import streams as st


def reject(func, *args):
    try:
        func(*args)
    except (ValueError, FileNotFoundError):
        return
    raise AssertionError("bad evidence accepted")


def check(path, temp):
    data, rows = score.score(path)
    assert data["meta"]["synthetic"] and len(rows) == 32
    assert sum(r["recorded"] for r in data["groups"]) == 624
    for phase, n in (("cold", 26), ("startup", 4), ("update", 22)):
        for solver, r in data["phases"][phase]["solvers"].items():
            assert r["passed"] == r["total"] == n, (phase, solver, r)
    for part in data["cold_over_update"].values():
        assert part["both"] == 22 and part["macro_ratio"] > 0
    assert all(r["total_us"] for group in rows.values() for r in group)

    # Suppress the final two measurements of a five-row cold group. The
    # other three rows still have three trials. A bad gate rejects one.
    logs = list(map(json.loads, path.read_text().splitlines()))
    g = logs[1]
    assert g["group"] == "cold/box/xqp"
    g["status"] = "timeout"
    g["trials"] = g["trials"][:-2]
    g["trials"][0]["errors"][4] = 1.00001e-6
    # Pad a synthetic counter vector to guarantee an oversized test group
    # independent of how compressible a particular machine's timings are.
    for i, t in enumerate(logs[-1]["trials"]):
        t["work"] = list(range(80*i, 80*(i+1)))
    partial = temp/"faults.jsonl"
    partial.write_bytes(b"".join(shards.line(r) for r in logs))
    changed, rows = score.score(partial)
    assert changed["phases"]["cold"]["solvers"]["xqp"]["passed"] == 23
    assert changed["phases"]["update"] == data["phases"]["update"]
    incomplete = rows["cold", "box", "xqp"][-1]
    assert incomplete["total_us"] is None and incomplete["outcome"] == "incomplete:timeout"

    # Force splits on the tiny fixture, then fail closed on hash drift,
    # dropped shards, or invalid repeat order.
    shards.MAX = 1400
    directory = temp/"parts"
    shards.pack(partial, directory)
    manifest = directory/"manifest.csv"
    assert score.score(manifest) == (changed, rows)
    with manifest.open() as f:
        parts = list(csv.DictReader(f))
    assert len(parts) > 33
    file = directory/parts[-1]["file"]
    original = file.read_bytes()
    file.write_bytes(original[:-1]+bytes([original[-1] ^ 1]))
    reject(score.score, manifest)
    file.write_bytes(original)
    omitted = directory/"missing.csv"
    omitted.write_text("\n".join(manifest.read_text().splitlines()[:-1])+"\n")
    reject(score.score, omitted)
    logs[-1]["trials"][0]["rep"] = 3
    invalid = temp/"invalid.jsonl"
    invalid.write_bytes(b"".join(shards.line(r) for r in logs))
    reject(score.score, invalid)
    assert sum(g[-1] for g in st.groups(st.SHAPES)) == 3400


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("synthetic_evidence", type=Path)
    args = ap.parse_args()
    if not __debug__:
        ap.error("do not disable assertions")
    with tempfile.TemporaryDirectory() as directory:
        check(args.synthetic_evidence, Path(directory))
    print("Synthetic coverage, partial rows, gates, split archives and corruption checks passed.")
