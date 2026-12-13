#!/usr/bin/env python3
"""Score all QPLIB groups, keeping KKT, upper checks and gap enclosures distinct."""
import argparse
from collections import Counter
import csv
from decimal import Decimal as D, Inexact, localcontext
import gzip
import json
import math
from pathlib import Path
from statistics import median

import qplib_io as q

TAGS = ("xqp", "osqp", "piqp", "proxqp")
FIELDS = ("primal", "dual", "normal", "gap")
GATE = 1e-6


def valid(value):
    return value is not None and 0 <= value <= GATE


def enclosure(audit):
    if not audit or "error" in audit:
        return False
    if audit["lower"] is None or audit["upper"] is None:
        if audit["normalized_width"] is not None or audit["width_le_gate"]:
            raise ValueError("width reported without two bounds")
        return False
    with localcontext() as ctx:
        ctx.prec = 5000
        ctx.traps[Inexact] = True
        lower, upper = D(audit["lower"]), D(audit["upper"])
        width = upper-lower
        ok = D(0) <= width <= D("1e-6")*(1+max(abs(lower), abs(upper)))
    if ok != audit["width_le_gate"] or (width < 0) != audit["inconsistent"]:
        raise ValueError("contradictory gap flags")
    return ok


def classify(case, group):
    ref = case["info"].get("reference", {})
    check = case["info"].get("usable_upper", False)
    trials = group["trials"]
    row = dict(name=case["name"], solver=group["solver"], group=group["state"],
               reference=ref.get("source", "unavailable"), upper_checked=check,
               result="", verified=False, exact_candidate=False, enclosed=False,
               native_us=None, setup_us=None, solve_us=None, binding_us=None)
    for name in (*FIELDS, "excess", "enclosure_width"):
        row[name] = None
    if group["state"] != "completed":
        if trials:
            raise ValueError("unexpected partial group")
        row["result"] = group["state"]
        return row
    if len(trials) != 3:
        raise ValueError("incomplete group")
    for k, name in enumerate(FIELDS):
        values = [r["errors"][k] for r in trials]
        if None not in values:
            row[name] = max(values)
    extras = [r["excess"] for r in trials]
    if check and None not in extras:
        row["excess"] = max(extras)
    if not check and extras != [None]*3:
        raise ValueError("upper bound applied to a KKT-only case")
    audits = [group["audits"].get(r.get("vector_sha256")) for r in trials]
    widths = [a.get("normalized_width") if a else None for a in audits]
    if None not in widths:
        row["enclosure_width"] = max(widths)
    row["exact_candidate"] = all(a is not None and a.get("exact_primal", False) for a in audits)
    row["enclosed"] = all([enclosure(a) for a in audits])
    statuses = {r["status"] for r in trials}
    if statuses != {"solved"}:
        row["result"] = "status:"+"|".join(sorted(statuses))
        return row
    bad = [key for key in FIELDS if not valid(row[key])]
    if any(r["objective"] is None for r in trials):
        bad.append("nonfinite")
    if check and not valid(row["excess"]):
        bad.append("upper")
    if any(a and a.get("inconsistent") for a in audits):
        bad.append("inconsistent_bounds")
    if bad:
        row["result"] = "gate:"+"|".join(bad)
        return row
    row.update(verified=True, result="verified")
    for total, setup, solve, _ in (r["us"] for r in trials):
        if (any(t is None or not math.isfinite(t) or t < 0 for t in (total, setup, solve)) or
                not total or not math.isclose(total, setup+solve, rel_tol=1e-12)):
            row["result"] = "verified_no_timer"
            return row
    for k, name in enumerate(("native_us", "setup_us", "solve_us", "binding_us")):
        vals = [r["us"][k] for r in trials]
        if None not in vals:
            row[name] = median(vals)
    return row


def score(path):
    with (gzip.open(path, "rt") if path.suffix == ".gz" else path.open()) as f:
        meta = json.loads(next(f))["meta"]
        cases = [json.loads(l) for l in f]
    if ((meta["header"], meta["repeats"], meta["gate"], meta["tolerance"], meta["load_cap"],
         meta["group_cap"], meta["memory"]) != (q.HEADER, 3, GATE, 1e-7, 60, 15, 2*1024**3)):
        raise ValueError("unexpected solver or settings")
    q.manifest()
    for k, v in meta["files"].items():
        if Path(k).name != k or q.digest(q.HERE/k) != v:
            raise ValueError("local tool differs from run")
    refs = (q.HERE/"references.jsonl")
    if q.digest(refs) != meta["references"]:
        raise ValueError("reference checks changed")
    known = {r["name"]:r for r in map(json.loads, refs.read_text().splitlines())}
    expected = (["toy_CCB", "toy_CCL", "toy_DCL"] if meta["synthetic"] else
                [r["id"] for r in q.inventory()])
    if [c["name"] for c in cases] != expected:
        raise ValueError("wrong case set or order")
    rows = []
    lookup = {}
    for c in cases:
        if c["info"] and not meta["synthetic"] and c["info"] != known[c["name"]]:
            raise ValueError("reference audit mismatch")
        if sorted(g["solver"] for g in c["groups"]) != sorted(TAGS):
            raise ValueError("missing or repeated solver")
        for g in c["groups"]:
            r = classify(c, g)
            rows.append(r)
            lookup[r["name"], r["solver"]] = r
    summary = dict(meta=meta, count=len(cases), solvers={}, pairs={})
    for tag in TAGS:
        subset = [r for r in rows if r["solver"] == tag]
        ok = [r for r in subset if r["verified"]]
        summary["solvers"][tag] = dict(passed=len(ok),
            kkt_only=sum(not r["upper_checked"] for r in ok),
            source_checked=sum(r["upper_checked"] and r["reference"] == "sol" for r in ok),
            constructed_checked=sum(r["upper_checked"] and r["reference"] != "sol" for r in ok),
            passed_and_enclosed=sum(r["enclosed"] for r in ok),
            passed_and_exact_primal=sum(r["exact_candidate"] for r in ok),
            outcomes=dict(Counter(r["result"] for r in subset)))
        if tag == "xqp":
            continue
        state = Counter()
        ratios = []
        for name in expected:
            x, b = lookup[name, "xqp"], lookup[name, tag]
            state[x["verified"], b["verified"]] += 1
            if x["native_us"] and b["native_us"]:
                ratios.append(b["native_us"]/x["native_us"])
        summary["pairs"][tag] = dict(both=state[True,True], xqp_only=state[True,False],
            control_only=state[False,True], neither=state[False,False], timed=len(ratios),
            xqp_faster=sum(v>1 for v in ratios),
            median_control_over_xqp=median(ratios) if ratios else None)
    return summary, rows


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("log", type=Path)
    ap.add_argument("--rows", type=Path)
    args = ap.parse_args()
    data, rows = score(args.log)
    print(json.dumps(data, allow_nan=False, indent=2))
    if args.rows:
        with args.rows.open("w", newline="") as f:
            out = csv.DictWriter(f, list(rows[0]), lineterminator="\n")
            out.writeheader()
            out.writerows(rows)
