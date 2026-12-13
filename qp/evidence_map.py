#!/usr/bin/env python3
"""Offline outcome and recorded-shape map. No imports of solver adapters or source arrays."""
from collections import Counter
from hashlib import sha256
import json
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parent
sys.path[:0] = [str(ROOT / p) for p in (".", "holdout", "oqp", "fresh")]
from holdout import score as mm
from oqp import score as oqp
from fresh import score as qplib

SOLVERS = mm.SOLVERS
MM = [[ROOT / "holdout" / "evidence" / f"{stage}-v{v}.jsonl.gz"
       for stage in ("smoke", "rest")] for v in (5, 6, 7)]
OQP = ROOT / "oqp" / "evidence-v8" / "manifest.csv"
FRESH = ROOT / "fresh" / "evidence-v9" / "v9.jsonl.gz"
DIGEST = "d936a29b2ea40ccba3af17560fcbb21043b9637588bf2a2db299f330f22a5e73"


def category(outcome):
    if outcome in ("verified", "verified_no_timer"):
        return "pass"
    if outcome in ("timeout", "incomplete:timeout"):
        return "wall"
    if outcome == "status:profile_limit":
        return "profile"
    if outcome.startswith("status:"):
        return "other_status"
    if outcome.startswith("gate:"):
        return "gate"
    raise ValueError("unknown outcome: " + outcome)


def summarize(entries):
    """A row is one case or one requested stream position, never a repetition."""
    records = list(entries)
    counts = {}
    for tag in SOLVERS:
        values = [r[tag] for r in records]
        counts[tag] = dict(buckets=Counter(map(category, values)), outcomes=Counter(values))
    paired_misses = Counter()
    for r in records:
        what = category(r["xqp"])
        if what != "pass" and any(category(r[t]) == "pass" for t in SOLVERS[1:]):
            paired_misses[what] += 1
    return dict(count=len(records), solvers=counts, xqp_misses_with_any_control_pass=paired_misses)


def ranges(entries):
    shapes = list(entries)
    return {field: [min(s[field] for s in shapes), max(s[field] for s in shapes)]
            for field in shapes[0]}


def maros():
    first = mm.load(MM[0], partial=False)[1]
    result = {}
    for version, files in enumerate(MM, start=5):
        rows = first if version == 5 else mm.load(files, partial=True)[1]
        codes = {}
        for key, r in rows.items():
            has_controls = any(r[tag][0] != "missing" for tag in SOLVERS[1:])
            if r["shape"] != first[key]["shape"] or (version > 5 and has_controls):
                raise ValueError("revision structure or control mismatch")
            codes[key] = {t: (r if t == "xqp" else first[key])[t][0] for t in SOLVERS}
        overall = summarize(codes.values())
        overall["above_skyline_proxy"] = summarize(
            codes[key] for key, r in rows.items() if "above_profile_proxy" in r["strata"])
        overall["recorded_ranges"] = {
            kind: ranges(r["shape"] for key, r in rows.items()
                         if category(codes[key]["xqp"]) == kind)
            for kind in overall["solvers"]["xqp"]["buckets"]}
        overall["strata"] = {s: summarize(codes[key] for key, r in rows.items() if s in r["strata"])
                             for s in ("tier1", "tier2", "tier3", "tier4", "diagonal_P", "coupled_P")}
        result[f"v{version}"] = overall
    return result


def online():
    data, rows = oqp.score(OQP)
    result = dict(shapes=data["meta"]["streams"],
                  timeouts=[r for r in data["groups"] if r["status"] == "timeout"])
    for label, phase, window in (("cold", "cold", slice(None)),
                                 ("startup", "ordered", slice(1)),
                                 ("update", "ordered", slice(1, None))):
        each = {}
        for name in result["shapes"]:
            lists = [rows[phase, name, solver][window] for solver in SOLVERS]
            each[name] = [dict(zip(SOLVERS, [r["outcome"] for r in pos], strict=True))
                          for pos in zip(*lists, strict=True)]
        section = summarize(item for seq in each.values() for item in seq)
        section["per_stream"] = {name: summarize(seq) for name, seq in each.items()}
        section["macro_coverage"] = {tag: node["macro_coverage"] for tag, node in
                                    data["phases"][label]["solvers"].items()}
        result[label] = section
    result["xqp_cold_over_update"] = data["cold_over_update"]["xqp"]
    return result


def fresh():
    data, rows = qplib.score(FRESH)
    table = {(r["name"], r["solver"]): r["result"] for r in rows}
    info = [json.loads(line) for line in (FRESH.parent.parent / "references.jsonl").read_text().splitlines()]
    codes = {r["name"]: {tag: table[r["name"], tag] for tag in SOLVERS} for r in info}
    result = summarize(codes.values())
    result["verification"] = data["solvers"]
    result["finite_xqp_widths"] = [r["enclosure_width"] for r in rows
                                    if r["solver"] == "xqp" and r["enclosure_width"] is not None]
    fields = ("n", "m", "matrix_rows", "p_nnz", "a_nnz")
    result["recorded_ranges"] = {
        kind: ranges({k: row[k] for k in fields} for row in info
                     if category(codes[row["name"]]["xqp"]) == kind)
        for kind in result["solvers"]["xqp"]["buckets"]}
    result["by_row_type"] = {
        label: summarize(codes[r["name"]] for r in info if bool(r["m"]) == has_linear_rows)
        for label, has_linear_rows in (("box_only", False), ("linear_rows", True))}
    return result


if __name__ == "__main__":
    h = sha256()
    for path in (*MM[0], *MM[1], *MM[2], OQP, FRESH):
        h.update(path.read_bytes())
    if h.hexdigest() != DIGEST:
        raise ValueError("unexpected journal set")
    print(json.dumps(dict(maros=maros(), oqp_v8=online(), qplib_v9=fresh()),
                     allow_nan=False, indent=2, sort_keys=True))
