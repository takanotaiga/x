#!/usr/bin/env python3
"""Candidate-only v13 follow-up. Reuse the frozen runner, scorer and archived controls."""
import argparse
from collections import Counter
import csv
import gzip
import json
from pathlib import Path
from statistics import median
import sys

import qplib_io as q
import score
import bench  # Adds the older holdout directory to sys.path; import local score first.

HEADER = "ecdb85573ad6dd3e81d548fe0de2360b5fd3be9420ab587e8d1c06388e9978c2"
ARCHIVE = q.HERE / "v9.jsonl.gz"
PREVIOUS = "cf8cd568582630759cf49df2a8600e30a140babfcebf1665cf8d94449981f7e5"
SCORER = "f7e301716102f7b8c6b43a615197e9adc4ec6b53c5265efb73b684bfc991c9f4"
ONLY = ("xqp",)


def prior():
    if q.digest(ARCHIVE) != PREVIOUS or q.digest(score.__file__) != SCORER:
        raise ValueError("archived evidence or scorer changed")
    with gzip.open(ARCHIVE, "rt") as f:
        original = json.loads(next(f))["meta"]
    if original["header"] != q.HEADER:
        raise ValueError("wrong base revision")
    return original


def provenance():
    return dict(previous=PREVIOUS, candidate=q.digest(__file__),
                plan=q.digest(q.HERE / "PLAN-v13.md"), scorer=SCORER, solvers=list(ONLY))


def verify(meta, original):
    expected = dict(original, header=HEADER, bridge=meta["bridge"], followup=provenance())
    if meta["synthetic"]:
        # Local synthetic checks may run on another CPU/compiler.
        for k in ("synthetic", "cpu", "python", "compiler", "platform", "versions"):
            expected[k] = meta[k]
    if meta != expected:
        raise ValueError("candidate metadata differs outside the allowed fields")


def run():
    original = prior()
    campaign = bench.campaign

    def candidate(args, public, lib, meta):
        meta["followup"] = provenance()
        verify(meta, original)
        if args.resume and not (args.out / "metadata.json").is_file():
            raise ValueError("resume requires a previous journal")
        if bench.SOLVERS != ONLY:
            raise ValueError("candidate only")
        campaign(args, public, lib, meta)

    q.HEADER = HEADER
    bench.SOLVERS = ONLY
    bench.campaign = candidate
    bench.main()


def pairs(new, reference):
    state, ratios = Counter(), []
    for x, ref in zip(new, reference, strict=True):
        if x["name"] != ref["name"]:
            raise ValueError("case order mismatch")
        state[x["verified"], ref["verified"]] += 1
        if x["native_us"] and ref["native_us"]:
            ratios.append(ref["native_us"]/x["native_us"])
    return dict(both=state[True, True], v13_only=state[True, False],
                reference_only=state[False, True], neither=state[False, False],
                timed=len(ratios), v13_faster=sum(v > 1 for v in ratios),
                median_reference_over_v13=median(ratios) if ratios else None)


def compare(path):
    original = prior()
    tags = score.TAGS
    try:
        q.HEADER = HEADER
        score.TAGS = ONLY
        data, rows = score.score(path)
    finally:
        q.HEADER = original["header"]
        score.TAGS = tags
    verify(data["meta"], original)
    if data["meta"]["synthetic"]:
        return data, rows
    archived, old_rows = score.score(ARCHIVE)
    data["archived_solvers"] = archived["solvers"]
    for tag in tags:
        matched = [r for r in old_rows if r["solver"] == tag]
        data["pairs"]["xqp_v9" if tag == "xqp" else tag] = pairs(rows, matched)
    return data, rows


if __name__ == "__main__":
    if sys.argv[1:2] == ["run"]:
        del sys.argv[1]
        run()
    else:
        ap = argparse.ArgumentParser(description=__doc__)
        ap.add_argument("command", choices=["score"])
        ap.add_argument("log", type=Path)
        ap.add_argument("--rows", type=Path)
        args = ap.parse_args()
        summary, entries = compare(args.log)
        print(json.dumps(summary, allow_nan=False, indent=2))
        if args.rows:
            with args.rows.open("w", newline="") as f:
                writer = csv.DictWriter(f, list(entries[0]), lineterminator="\n")
                writer.writeheader()
                writer.writerows(entries)
