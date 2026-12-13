#!/usr/bin/env python3
"""Numerical checks of the GAF1 anchor prediction study; no video required."""
from pathlib import Path
import hashlib
import json
import math
import sys
from inspect_gaf import verify_choice

HERE = Path(__file__).resolve().parent
PREVIOUS = HERE.parent / "chroma-sensitivity"
LAB = HERE.parent / "chroma"
FROZEN = "beef9acdb13db802e26b7c3368e27d29fc02a72d16193fc2402a82184664317d"
NEW_CPP = "3f1b4641d22b9c4a3017e38e83e5e1fbdfb0c35365bbbdd5c76d4ebe89660a3d"
NEW_BIN = "6c9f9feaf389ce41f0074f640d995d37a77ca552dcde86289ad1d5e9c76d25c5"


def require(ok, detail):
    if not ok:
        raise ValueError(detail)


def read(path, sha=None):
    data = path.read_bytes()
    require(not sha or hashlib.sha256(data).hexdigest() == sha, f"hash changed: {path.name}")
    return json.loads(data)


def compare(**curves):
    """Integrate each segment clipped to the common interval; no extrapolation."""
    curves = {name: sorted(points) for name, points in curves.items()}
    for name, points in curves.items():
        if len(points) < 2 or not all(x < y and 0 < a < b for (x, a), (y, b)
                                     in zip(points, points[1:])):
            return {"status": "non-monotone " + name}
    low = max(v[0][0] for v in curves.values())
    high = min(v[-1][0] for v in curves.values())
    if low >= high:
        return {"status": "no common interval"}
    averages = {}
    for name, points in curves.items():
        total = 0.
        for (x, a), (y, b) in zip(points, points[1:]):
            lo, hi = max(low, x), min(high, y)
            if lo < hi:
                # For a linear segment the midpoint value equals its mean.
                total += (hi-lo)*(math.log(a)+math.log(b/a)*((lo+hi)/2-x)/(y-x))
        averages[name] = total/(high-low)

    def delta(x, y):
        return round(100*math.expm1(averages[x]-averages[y]), 6)

    report = {"status": "ok", "support": [low, high], "gaf_vs_original_pct": delta("gaf", "original")}
    if "x265" in curves:
        report["gaf_vs_x265_pct"] = delta("gaf", "x265")
        report["original_vs_x265_pct"] = delta("original", "x265")
    return report


def test():
    a = [(0, 100), (2, 400), (3, 800)]
    b = [(1, 100), (2.5, 400)]
    c = [(1, 200), (2, 400), (2.5, 800)]
    z = compare(gaf=b, original=a, x265=c)
    require(z["support"] == [1, 2.5], "clipped intersection")
    require(abs(z["gaf_vs_original_pct"]-100*(2**(-.75)-1)) <= 1e-6, "integration")
    require(compare(gaf=b, original=[(2.5, 101), (4, 103)])["status"] == "no common interval",
            "single contact")
    require(compare(gaf=b, original=[(2, 100), (3, 99)])["status"] == "non-monotone original",
            "no pruning")


def audit():
    protocol = read(HERE / "protocol.json", FROZEN)
    prior = read(PREVIOUS / "protocol.json", protocol["prior_sha256"])
    old = read(PREVIOUS / "observations.json", protocol["prior_data_sha256"])
    published = read(LAB / "cq1-results.json", prior["q24_results_sha256"])
    q24 = read(LAB / "cq1-frozen.json", prior["q24_freeze_sha256"])
    require(protocol["original_sha256"] == q24["base_cpp_sha256"], "original code")
    require(protocol["original_binary_sha256"] == prior["base_binary_sha256"], "original binary")
    doc = read(HERE / "observations.json")
    require(doc["protocol_sha256"] == FROZEN and doc["cpp_sha256"] == NEW_CPP
            and doc["exe_sha256"] == NEW_BIN, "different prototype")
    require(doc["patch_sha256"] == hashlib.sha256((HERE / "gaf.patch").read_bytes()).hexdigest(),
            "patch changed")
    base = {(r["input"], r.get("q", 24)): r for r in old["results"] + published["results"]}
    expected = [(name, q) for name in protocol["order"] for q in protocol["quantizers"]]
    require([(r["input"], r["q"]) for r in doc["results"]] == expected, "wrong six points")
    require(doc["scalar_sha256"] == "c354048dea151fbc961459b69f8de3512b60009e8384daa5ef9947b8e0e26a4b",
            "wrong scalar decoder")
    for row in doc["results"]:
        original = base[row["input"], row["q"]]
        require(original["source_sha256"] == row["source_sha256"], "different source clip")
        require(row["refined12_sha256"] == row["recovered12_sha256"], "inverse failure")
        require(row["decoded_sha256"] == row["display12_sha256"], "display mismatch")
        require(row["bytes"] > 16 and row["entropy_input_bytes"] > 16, "empty stream")
        tag = row["input"]
        q = row["q"]
        spec, = (c for c in q24["tests"] if c[0] == tag)
        n = spec[3]
        anchors = [min(i+8, n-1) for i in range(0, n-1, 8)]
        for name, total in (("current", row["bytes"]), ("baseline", original["base_bytes"])):
            detail = row[name]
            require([detail[k] for k in ("width", "height", "frames", "q")] == spec[1:4]+[q], name)
            require(detail["bytes"] == total, "charged length")
            require(all(len(detail[k]) == n for k in ("picture", "field", "filter")), "packet count")
            require(min(detail["picture"]+detail["filter"]) >= 13, "short arithmetic packet")
            fields = [i for i, amount in enumerate(detail["field"]) if amount]
            require(fields == (anchors if name == "current" else []), "side packet placement")
            require(16+sum(sum(detail[k]) for k in ("picture", "filter", "field")) == total, "sum")
        old_bytes = old["packet_bytes"][tag][str(q)]
        orig = row["baseline"]
        require(orig["picture"][0] == old_bytes["intra"]
                and sum(orig["picture"][i] for i in anchors) == old_bytes["anchor"]
                and sum(orig["filter"]) == old_bytes["filter"], "old packet grouping")
        require([r["frame"] for r in row["choices"]] == anchors, "selection count")
        for trial in row["choices"]:
            verify_choice(trial, row["current"], q)
            for name in ("baseline","current"):
                values = trial[name+"_display"]
                require(all(math.isfinite(values[k]) for k in ("psnr", "ssim", "vmaf")), "P display")
        if not any(t["selected"] for t in row["choices"]):
            expected = original["base_decoded_sha256"] if q!=24 else spec[8]
            require(row["decoded_sha256"] == expected and row["metrics"] == original["before"],
                    "all-OFF display identity")
            require(row["bytes"] == original["base_bytes"]+9*len(anchors), "all-OFF byte count")
        for k, v in row.items():
            if k.endswith("_sha256"):
                require(len(v) == 64 and len(bytes.fromhex(v)) == 32, k)
        for stage in ("encode", "refine", "repack", "unpack", "orig_decode", "standalone"):
            event = row["times"][stage]
            require(0 < event["peak_rss_KiB"] <= 768*1024 and 0 <= event["wall_s"] < 1e6, stage)
        require(all(math.isfinite(v) for v in row["metrics"].values()), "invalid score")
    report = {"internal": {}, "common": {}}
    passed = True
    for name in protocol["order"]:
        orig = [base[name, q] for q in protocol["quantizers"]]
        trial = [r for r in doc["results"] if r["input"] == name]
        report["internal"][name] = {}
        report["common"][name] = {}
        for metric, idx in (("psnr", 2), ("ssim", 3), ("vmaf", None)):
            data = dict(gaf=[(r["metrics"][metric], r["bytes"]) for r in trial],
                        original=[(r["before"][metric], r["base_bytes"]) for r in orig])
            item = compare(**data)
            report["internal"][name][metric] = item
            threshold = 1 if metric == "vmaf" else -3
            passed &= item.get("gaf_vs_original_pct", float("inf")) <= threshold
            if idx is not None and name in prior["x265"]:
                control = [(r[idx], r[1]) for r in prior["x265"][name]]
                report["common"][name][metric] = compare(**data, x265=control)
    report["passed"] = passed
    return report


if __name__ == "__main__":
    test()
    observed = audit()
    if sys.argv[1:] == ["--print"]:
        print(json.dumps(observed, indent=2))
    elif not sys.argv[1:]:
        require(read(HERE / "rates.json") == observed, "reported estimates changed")
        print("GAF1 provenance, six observations and rate estimates verified")
    else:
        raise SystemExit("usage: python3 check_gaf.py [--print]")

