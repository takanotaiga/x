#!/usr/bin/env python3
"""Recompute OQP coverage and matched native times without the source data."""
import argparse
from collections import Counter
import csv
import gzip
from io import BytesIO
import json
import math
from pathlib import Path
from statistics import fmean, geometric_mean, median

import streams as st
import shards

GATES = ("primal", "dual", "normal", "gap", "objective")


def qualify(group, trials):
    if len(trials) != st.REPEATS:
        return "incomplete:"+group["status"], False, None
    codes = {r["status"] for r in trials}
    if codes != {"solved"}:
        return "status:"+"|".join(sorted(codes)), False, None
    bad = {k for r in trials for k, val in zip(GATES, r["errors"], strict=True)
           if val is None or not (0 <= val <= st.GATE)}
    if bad:
        return "gate:"+"|".join(sorted(bad)), False, None
    for total, setup, solve, _ in (r["us"] for r in trials):
        if (any(t is None or not math.isfinite(t) or t < 0 for t in (total, setup, solve))
                or not total or not math.isclose(total, setup+solve, rel_tol=1e-12)):
            return "verified_no_timer", True, None
    return "verified", True, median(r["us"][0] for r in trials)


def read_groups(path):
    with (BytesIO(shards.restore(path)) if path.suffix == ".csv" else
          gzip.open(path, "rt") if path.suffix == ".gz" else path.open()) as f:
        meta = json.loads(next(f))["meta"]
        st.manifest()
        expected = dict(header=st.HEADER, manifest=st.MANIFEST, plan=st.PLAN,
                        revision=st.REVISION, gate=st.GATE, tolerance=st.TOL,
                        repeats=st.REPEATS, memory=2*1024**3,
                        runner="0bb4ecd294e0ba646041e4ffc3a7ea26fc66943358b4aff0de81fd63e096e40f",
                        loader="26002c0ea4cbebe481647a4a4a67bf667f6e933268a76f9f7b521e307b3c4860")
        if any(meta[k] != v for k, v in expected.items()):
            raise ValueError("run metadata mismatch")
        shapes = st.TOY if meta["synthetic"] else st.SHAPES
        groups = {}
        for (phase, name, solver, _), raw in zip(st.groups(shapes), f, strict=True):
            g = json.loads(raw)
            n = shapes[name][0]
            if g["group"] != "/".join((phase, name, solver)):
                raise ValueError("group order or identity mismatch")
            if (len(g["trials"]) > n*st.REPEATS or
                    (g["status"] == "completed" and len(g["trials"]) != n*st.REPEATS)):
                raise ValueError("group length mismatch")
            for i, trial in enumerate(g["trials"]):
                if (trial["rep"], trial["row"]) != (i//n+1, i%n+1):
                    raise ValueError("invalid repeat or row order")
                if len(trial["errors"]) != len(GATES) or len(trial["us"]) != 4:
                    raise ValueError("invalid trial dimensions")
            groups[phase, name, solver] = g
    return meta, shapes, groups


def row_records(shapes, groups):
    records = {}
    for key, g in groups.items():
        phase, name, solver = key
        n = shapes[name][0]
        data = []
        for i in range(n):
            trials = g["trials"][i::n]
            outcome, verified, us = qualify(g, trials)
            def component(j):
                vals = [r["us"][j] for r in trials]
                return median(vals) if us and None not in vals else None
            previous = ("" if phase == "cold" or i == 0 else
                        "|".join(t["status"] for t in g["trials"][i-1::n]))
            data.append(dict(phase=phase, sequence=name, solver=solver, row=i+1,
                             group_status=g["status"], previous_status=previous,
                             repeats=len(trials), outcome=outcome, verified=verified,
                             total_us=us, setup_us=component(1), solve_update_us=component(2),
                             binding_us=component(3)))
        records[key] = data
    return records


def middle(values):
    return median(values) if values else None


def pair(x, y, field="total_us"):
    mutual = one = other = neither = 0
    ratios = []
    for a, b in zip(x, y, strict=True):
        if a["row"] != b["row"]:
            raise ValueError("timing comparison row mismatch")
        if a["verified"] and b["verified"]:
            mutual += 1
            if a[field] and b[field]:
                ratios.append(b[field]/a[field])
        elif a["verified"]:
            one += 1
        elif b["verified"]:
            other += 1
        else:
            neither += 1
    return dict(both=mutual, denominator_only=one, numerator_only=other, neither=neither,
                timed=len(ratios), denominator_faster=sum(v > 1 for v in ratios),
                median_ratio=middle(ratios))


def macro(pairs):
    medians = [p["median_ratio"] for p in pairs]
    return dict(macro_ratio=geometric_mean(medians) if all(medians) else None,
                **{k: sum(p[k] for p in pairs) for k in pairs[0] if k != "median_ratio"})


def stats(rows):
    return dict(rows=len(rows), passes=sum(r["verified"] for r in rows),
                outcomes=dict(Counter(r["outcome"] for r in rows)),
                **{"median_"+k: middle([r[k] for r in rows if r[k] is not None])
                   for k in ("total_us", "setup_us", "solve_update_us", "binding_us")})


def stream_time(g, rows):
    if not all(r["total_us"] for r in rows):
        return None
    return median(sum(t["us"][0] for t in g["trials"] if t["rep"] == i)
                  for i in range(1, st.REPEATS+1))


def score(path):
    meta, shapes, groups = read_groups(path)
    rows = row_records(shapes, groups)
    result = dict(meta=meta, phases={}, cold_over_update={}, streams={})
    for label, phase, sl in (("cold", "cold", slice(None)),
                             ("startup", "ordered", slice(1)),
                             ("update", "ordered", slice(1, None))):
        section = result["phases"][label] = dict(solvers={}, reference_over_xqp={})
        for solver in st.SOLVERS:
            each = {k: rows[phase, k, solver][sl] for k in shapes}
            counts = {k: stats(v) for k, v in each.items()}
            section["solvers"][solver] = dict(
                passed=sum(v["passes"] for v in counts.values()),
                total=sum(v["rows"] for v in counts.values()),
                macro_coverage=fmean(v["passes"]/v["rows"] for v in counts.values()),
                sequences=counts)
            if solver != "xqp":
                pairs = {k: pair(rows[phase, k, "xqp"][sl], v) for k, v in each.items()}
                section["reference_over_xqp"][solver] = dict(
                    **macro(list(pairs.values())), sequences=pairs)
    for solver in st.SOLVERS:
        ratios = {k: pair(rows["ordered", k, solver][1:], rows["cold", k, solver][1:])
                  for k in shapes}
        result["cold_over_update"][solver] = dict(**macro(list(ratios.values())), sequences=ratios)
    for k in shapes:
        whole = {tag: stream_time(groups["ordered", k, tag], rows["ordered", k, tag])
                 for tag in st.SOLVERS}
        result["streams"][k] = dict(
            complete_stream_us=whole,
            reference_over_xqp={tag: whole[tag]/whole["xqp"] if whole["xqp"] and whole[tag] else None
                                for tag in st.SOLVERS[1:]})
    result["groups"] = [{k: v for k, v in g.items() if k != "trials"} |
                        {"recorded": len(g["trials"])} for g in groups.values()]
    return result, rows


def group_rows(result):
    for g in result["groups"]:
        phase, name, solver = g["group"].split("/")
        label = "update" if phase == "ordered" else "cold"
        def read(part):
            return result["phases"][part]["solvers"][solver]["sequences"][name]
        stats = read(label)
        init = read("startup") if phase == "ordered" else {}
        stream = result["streams"][name]["complete_stream_us"][solver]
        yield dict(phase=label, sequence=name, solver=solver,
                   group_status=g["status"], group_wall_s=g["wall_s"], records=g["recorded"],
                   passes=stats["passes"], total=stats["rows"],
                   median_total_us=stats["median_total_us"],
                   median_setup_us=stats["median_setup_us"],
                   median_solve_update_us=stats["median_solve_update_us"],
                   median_binding_us=stats["median_binding_us"],
                   startup_pass=init.get("passes"), startup_setup_us=init.get("median_setup_us"),
                   startup_solve_us=init.get("median_solve_update_us"),
                   startup_total_us=init.get("median_total_us"),
                   stream_us=stream if phase == "ordered" else None)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("log", type=Path, help="manifest.csv or unsplit JSONL")
    ap.add_argument("--rows", type=Path, help="all groups and rows, including timeouts")
    ap.add_argument("--groups", type=Path, help="one summary row per phase/sequence/solver")
    args = ap.parse_args()
    result, rows = score(args.log)
    if args.rows:
        with args.rows.open("w", newline="") as f:
            writer = csv.DictWriter(f, list(next(iter(rows.values()))[0]), lineterminator="\n")
            writer.writeheader()
            for seq in rows.values():
                writer.writerows(seq)
    if args.groups:
        summary = list(group_rows(result))
        with args.groups.open("w", newline="") as f:
            writer = csv.DictWriter(f, list(summary[0]), lineterminator="\n")
            writer.writeheader()
            writer.writerows(summary)
    print(json.dumps(result, allow_nan=False, indent=2))


if __name__ == "__main__":
    main()
