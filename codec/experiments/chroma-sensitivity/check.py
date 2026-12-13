#!/usr/bin/env python3
"""Recompute the fixed three-point comparisons; no media or codec required."""
import hashlib
import json
from math import expm1, isclose, isfinite, log
from pathlib import Path
import sys

HERE = Path(__file__).resolve().parent
LAB = HERE.parent / "chroma"
FREEZE = "22f7c2d485b4f1b0df5d2b75445fad408d2ca09d7f6b4954b6ac05ca41ce5912"


def check(condition, message):
    if not condition:
        raise ValueError(message)


def read(path, digest=None):
    raw = path.read_bytes()
    check(not digest or digest == hashlib.sha256(raw).hexdigest(), path.name + " changed")
    return json.loads(raw)


def log_bytes(curve, x):
    for (x0, y0), (x1, y1) in zip(curve, curve[1:]):
        if x0 <= x <= x1:
            return log(y0) + (x-x0)/(x1-x0)*log(y1/y0)
    raise ValueError("no extrapolation")


def compare(curves):
    """Mean log-byte differences over exactly the same support for all curves."""
    data = {key: sorted(values) for key, values in curves.items()}
    for key, curve in data.items():
        if len(curve) < 2 or not all(x0 < x1 and 0 < y0 < y1
                                    for (x0, y0), (x1, y1) in zip(curve, curve[1:])):
            return {"status": "non-monotone " + key}
    lo = max(c[0][0] for c in data.values())
    hi = min(c[-1][0] for c in data.values())
    if hi <= lo:
        return {"status": "no common interval"}
    knots = sorted({lo, hi} | {x for c in data.values() for x, _ in c if lo < x < hi})
    means = {}
    for name, curve in data.items():
        vals = [log_bytes(curve, x) for x in knots]
        means[name] = sum((b-a)*(u+v)/2 for a, b, u, v in
                          zip(knots, knots[1:], vals, vals[1:]))/(hi-lo)
    delta = lambda a, b: round(100*expm1(means[a]-means[b]), 6)
    result = {"status": "ok", "support": [lo, hi], "cqa_vs_base_pct": delta("cqa", "base")}
    if "x265" in data:
        result.update(base_vs_x265_pct=delta("base", "x265"), cqa_vs_x265_pct=delta("cqa", "x265"))
    return result


def self_test():
    fixed = {"base": [(1, 200), (3, 800)], "cqa": [(1.5, 200), (2, 400), (2.5, 800)],
             "x265": [(1, 400), (2.5, 800), (4, 1600)]}
    r = compare(fixed)
    check(r["support"] == [1.5, 2.5] and abs(r["cqa_vs_base_pct"]) < 1e-8, "interior knots")
    expected = 100*(2**(-2/3)-1)
    check(isclose(r["cqa_vs_x265_pct"], expected, abs_tol=1e-6), "rate sign")
    fixed["base"] = [(2.5, 3), (3, 4)]
    check(compare(fixed)["status"] == "no common interval", "single point")
    fixed["base"] = [(2, 5), (3, 4)]
    check(compare(fixed)["status"] == "non-monotone base", "invalid frontier")


def audit():
    protocol = read(HERE / "protocol.json", FREEZE)
    old = read(LAB / "cq1-results.json", protocol["q24_results_sha256"])
    details = read(LAB / "cq1-frozen.json", protocol["q24_freeze_sha256"])
    check(old["freeze_sha256"] == protocol["q24_freeze_sha256"], "Q24 provenance")
    check(old["binary_sha256"] == protocol["capsule_binary_sha256"], "different CQA1 binary")
    archive = read(HERE / "observations.json")
    check(archive["protocol_sha256"] == FREEZE, "different protocol")
    cases = protocol["cases"]
    q_values = protocol["timeline"]
    rows = {(r["input"], 24): r for r in old["results"]}
    check(len(rows) == len(old["results"]) == len(cases), "wrong Q24 count")
    for r in archive["results"]:
        key = r["input"], r["q"]
        check(key not in rows and r["q"] in (20, 28), "repeated or unknown point")
        check(r["source_sha256"] == rows[r["input"], 24]["source_sha256"], "input mismatch")
        check(r["base_sha256"] == r["recovered_sha256"], "embedded base changed")
        for field in ("source", "base", "base_decoded", "recovered", "decoded", "encoded", "luma"):
            digest = r[field + "_sha256"]
            check(len(digest) == 64 and len(bytes.fromhex(digest)) == 32, "bad SHA-256")
        for stage in ("encode_super", "refine", "repack", "decode_base", "fit", "standalone"):
            event = r["times"][stage]
            check(0 <= event["wall_s"] < 1e6 and 0 < event["peak_rss_KiB"] <= 768*1024, stage)
        rows[key] = r
    check(set(rows) == {(tag, q) for tag in cases for q in q_values}, "missing points")
    check(set(cases) == {case[0] for case in details["tests"]}, "wrong clips")
    for r in rows.values():
        check(r["bytes"] == r["base_bytes"]+r["overhead"] and 25 <= r["overhead"] <= 16404,
              "capsule accounting")
        check(all(isfinite(r[group][k]) for group in ("before", "after")
                  for k in ("psnr", "ssim", "psnr_y", "ssim_y", "vmaf")), "nonfinite metric")
        check(all(r["before"][k] == r["after"][k] for k in ("psnr_y", "ssim_y", "vmaf")),
              "unexpected luma change")

    for (tag, q), row in rows.items():
        split = archive["packet_bytes"][tag][str(q)]
        check(set(split) == {"intra", "anchor", "bidirectional", "filter"}
              and min(split.values()) > 0 and sum(split.values())+16 == row["base_bytes"],
              "packet accounting")

    report = {"own": {}, "external": {}, "screen": {}}
    for q in q_values:
        group = [rows[case, q] for case in cases]
        non_regression = all(r["after"][k] > r["before"][k] for r in group for k in ("psnr", "ssim"))
        enough = [r["input"] for r in group if round(r["after"]["ssim"]-r["before"]["ssim"], 6) >= .001]
        rate_ok = all(r["bytes"]*100 <= 101*r["base_bytes"] for r in group)
        report["screen"][str(q)] = {"clips_at_least_0.001_ssim": enough,
                                    "passed": non_regression and len(enough) >= 2 and rate_ok}
    for case in cases:
        group = [rows[case, q] for q in q_values]
        report["own"][case] = {}
        for metric, col in (("psnr", 2), ("ssim", 3), ("vmaf", None)):
            curves = {"base": [(r["before"][metric], r["base_bytes"]) for r in group],
                      "cqa": [(r["after"][metric], r["bytes"]) for r in group]}
            report["own"][case][metric] = compare(curves)
            if case in protocol["x265"] and col is not None:
                curves["x265"] = [(r[col], r[1]) for r in protocol["x265"][case]]
                report["external"].setdefault(case, {})[metric] = compare(curves)
    report["external_passed"] = all(r.get("cqa_vs_x265_pct", float("inf")) <= -5
                                    for case in report["external"].values() for r in case.values())
    return report


if __name__ == "__main__":
    self_test()
    result = audit()
    if sys.argv[1:] == ["--print"]:
        print(json.dumps(result, indent=2))
    elif not sys.argv[1:]:
        check(read(HERE / "rates.json") == result, "reported comparisons changed")
        print("Nine points, protocol, recorded invariants and rate integrals verified")
    else:
        raise SystemExit("usage: python3 check.py [--print]")

