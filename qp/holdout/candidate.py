#!/usr/bin/env python3
"""Append xqp-only measurements without changing a control result or timer.

  candidate.py run [same arguments as run.py]
  candidate.py score --original smoke.jsonl rest.jsonl --new new-smoke.jsonl new-rest.jsonl
"""
import argparse
import json
from pathlib import Path
import sys

import run
import score


def compare(original, new):
    original_meta, old = score.load(original, partial=False)
    new_meta, later = score.load(new, partial=True)
    for key in set(original_meta) | set(new_meta):
        if key not in ("header_sha256", "bridge_sha256") and original_meta[key] != new_meta[key]:
            raise ValueError(f"inconsistent metadata: {key}")
    out = []
    for name, row in old.items():
        fresh = later[name]
        if fresh["shape"] != row["shape"]:
            raise ValueError(f"different converted structure on {name}")
        if any((fresh[tag][0] != "missing") != (tag == "xqp") for tag in score.SOLVERS):
            raise ValueError(f"expected one new xqp record, no controls, on {name}")
        out.append(dict(row, previous=row["xqp"], xqp=fresh["xqp"]))
    by_name = {row["case"]: row for row in out}
    strata = {}
    for tag in score.STRATA:
        subset = [row for row in out if tag in row["strata"]]
        result = score.aggregate(subset)
        result["pairs"]["previous"] = score.paired(subset, "xqp", "previous")
        strata[tag] = result
    return dict(original=original_meta, new=new_meta, strata=strata,
                contrasts=[score.growth(by_name[a], by_name[b]) for a, b in score.CONTRASTS]), out


def main():
    if sys.argv[1:2] == ["run"]:
        del sys.argv[1]
        # Only narrow the measurement loop. All imports, validation,
        # timeouts, compilation, solver calls and log formats stay unchanged.
        run.SOLVERS = ("xqp",)
        run.main()
        return
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("command", choices=["score"])
    ap.add_argument("--original", type=Path, nargs=2, required=True)
    ap.add_argument("--new", type=Path, nargs=2, required=True)
    ap.add_argument("--cases", type=Path)
    args = ap.parse_args()
    summary, rows = compare(args.original, args.new)
    print(json.dumps(summary, allow_nan=False, indent=2))
    if args.cases:
        args.cases.write_text("".join(json.dumps(r, allow_nan=False)+"\n" for r in rows))


if __name__ == "__main__":
    main()
