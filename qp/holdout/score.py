#!/usr/bin/env python3
"""Score the frozen smoke and rest JSONL logs. Never load or solve a QP."""
import argparse
from collections import Counter
import csv
import gzip
from hashlib import sha256
import json
import math
from pathlib import Path
from statistics import median

from plan import SOLVERS

STRATA = ("all", "tier1", "tier2", "tier3", "tier4", "diagonal_P", "coupled_P",
          "without_LISWET", "within_profile_proxy", "above_profile_proxy")
CONTRASTS = [(f"CVXQP{i}_M", f"CVXQP{i}_L") for i in range(1, 4)] + [
    ("QGROW7", "QGROW22"), ("QSCFXM1", "QSCFXM3"), ("QSCTAP1", "QSCTAP3"),
    ("QSHIP04S", "QSHIP12S"), ("QSHIP04L", "QSHIP12L"),
    ("CONT-050", "CONT-200"), ("CONT-101", "CONT-201")]
ERRORS = ("primal", "dual", "normal", "gap", "objective")


def classify(row):
    if row is None:
        return "missing", None
    if row["group_status"] != "completed":
        if row["trials"] or row["group_status"] in ("verified", "verified_no_timer"):
            raise ValueError("unexpected group state or partial group")
        return row["group_status"], None
    trials = row["trials"]
    if len(trials) != 3:
        raise ValueError("incomplete group")
    codes = {r["status"] for r in trials}
    if codes != {"solved"}:
        return "status:" + "|".join(sorted(codes)), None
    bad = set()
    for r in trials:
        for label, v in zip(ERRORS, r["errors"], strict=True):
            if v is None or not (0 <= v <= 1e-6):
                bad.add(label)
    if bad:
        return "gate:" + "|".join(sorted(bad)), None
    times = []
    for r in trials:
        t, setup, solve, _ = r["us"]
        if (not all(v is not None and math.isfinite(v) and v >= 0 for v in (t, setup, solve))
                or not t or not math.isclose(t, setup+solve, rel_tol=1e-12)):
            return "verified_no_timer", None
        times.append(t)
    return "verified", median(times)


def paired(rows, candidate, reference):
    ratios = []
    both = one = other = neither = 0
    for row in rows:
        xok, x = row[candidate]
        rok, ref = row[reference]
        valid = ("verified", "verified_no_timer")
        if xok in valid and rok in valid:
            both += 1
            if x and ref:
                ratios.append(ref/x)
        elif xok in valid:
            one += 1
        elif rok in valid:
            other += 1
        else:
            neither += 1
    return dict(both=both, xqp_only=one, reference_only=other, neither=neither,
                both_timed=len(ratios),
                xqp_faster=sum(v > 1 for v in ratios),
                median_reference_over_xqp=median(ratios) if ratios else None)


def aggregate(cases):
    out = {"count": len(cases), "outcomes": {}, "pairs": {}}
    for tag in SOLVERS:
        out["outcomes"][tag] = dict(Counter(row[tag][0] for row in cases))
        if tag != "xqp":
            out["pairs"][tag] = paired(cases, "xqp", tag)
    return out


def growth(start, end):
    def ratio(a, b):
        return b/a if a and b else None
    left, right = start["shape"], end["shape"]
    return {
        "cases": [start["case"], end["case"]],
        "n_growth": end["n"]/start["n"],
        **{k+"_growth": ratio(left.get(k), right.get(k))
           for k in ("kkt_lower_nnz", "skyline_doubles")},
        "native_time_growth": {tag: ratio(start[tag][1], end[tag][1]) for tag in SOLVERS}}


def load(paths, partial):
    manifest = Path(__file__).with_name("inventory.csv")
    digest = sha256(manifest.read_bytes()).hexdigest()
    with manifest.open() as f:
        cases = {r["case"]: r for r in csv.DictReader(f)}
    records = {}
    shapes = {}
    settings = None
    stages = set()
    for path in paths:
        with (gzip.open(path, "rt") if path.suffix == ".gz" else path.open()) as f:
            meta = json.loads(next(f))["meta"]
            stage = meta.pop("stage")
            if stage not in ("smoke", "rest") or stage in stages:
                raise ValueError("unexpected or duplicated stage")
            stages.add(stage)
            if settings is None:
                settings = meta
            if (meta != settings or meta["inventory_sha256"] != digest or
                    meta["limit_bytes"] != 2*1024**3 or
                    (meta["gate"], meta["tol"], meta["repeats"]) != (1e-6, 1e-7, 3)):
                raise ValueError("input or settings mismatch")
            for line in f:
                r = json.loads(line)
                name, tag = r["case"], r["solver"]
                if cases[name]["stage"] != stage or tag not in SOLVERS or (name, tag) in records:
                    raise ValueError(f"unexpected or duplicated row {name} {tag}")
                shape = r["structure"]
                if ((shape and int(cases[name]["n"]) != shape["n"]) or
                        (not shape and not r["group_status"].startswith("load_")) or
                        shape != shapes.setdefault(name, shape)):
                    raise ValueError("mismatched structural metadata")
                records[name, tag] = r
    if len(records) != len(cases)*len(SOLVERS) and not partial:
        raise ValueError("incomplete run; use --partial to retain missing rows")
    result = {}
    for name, meta in cases.items():
        row = dict(case=name, n=int(meta["n"]), shape=shapes.get(name, {}))
        row["strata"] = ["all", "tier"+meta["tier"],
                         "diagonal_P" if int(meta["qnz"]) == 0 else "coupled_P"]
        if not name.startswith("LISWET"):
            row["strata"].append("without_LISWET")
        if row["shape"]:
            within = row["shape"]["skyline_doubles"] <= 24*1024**2
            row["strata"].append("within_profile_proxy" if within else "above_profile_proxy")
        for tag in SOLVERS:
            row[tag] = classify(records.get((name, tag)))
        result[name] = row
    return settings, result


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("logs", nargs="+", type=Path)
    ap.add_argument("--partial", action="store_true")
    ap.add_argument("--cases", type=Path, help="optional per-case JSONL classifications")
    args = ap.parse_args()
    settings, rows = load(args.logs, args.partial)
    summary = dict(settings=settings,
                   strata={s: aggregate([r for r in rows.values() if s in r["strata"]])
                           for s in STRATA},
                   contrasts=[growth(rows[a], rows[b]) for a, b in CONTRASTS])
    print(json.dumps(summary, allow_nan=False, indent=2))
    if args.cases:
        args.cases.write_text("".join(json.dumps(r, allow_nan=False)+"\n" for r in rows.values()))


if __name__ == "__main__":
    main()
