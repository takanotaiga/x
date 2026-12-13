#!/usr/bin/env python3
"""Numerical checks of the anchor-only GAL14 price study; no video required."""
from pathlib import Path
import hashlib
import json
import math
import sys

HERE = Path(__file__).resolve().parent
PREVIOUS = HERE.parent / "chroma-sensitivity"
LAB = HERE.parent / "chroma"
FROZEN = "3725352dc7d792e01e2d037f3bccf49bd1844e93aa2a1723dc168c69ecbbb96a"
NEW_CPP = "cd5ee481d0e050279eebc731086fc88534c2d6ef66f9baedade3bdb8f97009d1"
NEW_BIN = "b3abba126b162b3f54233db1d990652c7d30f2f426fad800fa2e6070a5c1bde8"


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

    report = {"status": "ok", "support": [low, high], "priced_vs_original_pct": delta("priced", "original")}
    if "x265" in curves:
        report["priced_vs_x265_pct"] = delta("priced", "x265")
        report["original_vs_x265_pct"] = delta("original", "x265")
    return report


def test():
    a = [(0, 100), (2, 400), (3, 800)]
    b = [(1, 100), (2.5, 400)]
    c = [(1, 200), (2, 400), (2.5, 800)]
    z = compare(priced=b, original=a, x265=c)
    require(z["support"] == [1, 2.5], "clipped intersection")
    require(abs(z["priced_vs_original_pct"]-100*(2**(-.75)-1)) <= 1e-6, "integration")
    require(compare(priced=b, original=[(2.5, 101), (4, 103)])["status"] == "no common interval",
            "single contact")
    require(compare(priced=b, original=[(2, 100), (3, 99)])["status"] == "non-monotone original",
            "no pruning")


def audit():
    protocol = read(HERE / "protocol.json", FROZEN)
    prior = read(PREVIOUS / "protocol.json", protocol["prior_sha256"])
    old = read(PREVIOUS / "observations.json", protocol["prior_data_sha256"])
    published = read(LAB / "cq1-results.json", prior["q24_results_sha256"])
    q24 = read(LAB / "cq1-frozen.json", prior["q24_freeze_sha256"])
    require(protocol["base_cpp_sha256"] == q24["base_cpp_sha256"], "original code")
    require(protocol["baseline_binary_sha256"] == prior["base_binary_sha256"], "original binary")
    doc = read(HERE / "observations.json")
    require(doc["protocol_sha256"] == FROZEN and doc["cpp_sha256"] == NEW_CPP
            and doc["exe_sha256"] == NEW_BIN, "different prototype")
    require(doc["patch_sha256"] == hashlib.sha256((HERE / "prices.patch").read_bytes()).hexdigest(),
            "patch changed")
    base = {(r["input"], r.get("q", 24)): r for r in old["results"] + published["results"]}
    expected = [(name, q) for name in protocol["order"] for q in protocol["quantizers"]]
    require([(r["input"], r["q"]) for r in doc["results"]] == expected, "wrong six points")
    for row in doc["results"]:
        original = base[row["input"], row["q"]]
        require(original["source_sha256"] == row["source_sha256"], "different source clip")
        require(row["refined12_sha256"] == row["recovered12_sha256"], "inverse failure")
        require(row["decoded_sha256"] == row["display12_sha256"], "display mismatch")
        require(row["bytes"] > 16 and row["entropy_input_bytes"] > 16, "empty stream")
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
            data = dict(priced=[(r["metrics"][metric], r["bytes"]) for r in trial],
                        original=[(r["before"][metric], r["base_bytes"]) for r in orig])
            item = compare(**data)
            report["internal"][name][metric] = item
            threshold = 1 if metric == "vmaf" else -3
            passed &= item.get("priced_vs_original_pct", float("inf")) <= threshold
            if idx is not None:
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
        print("Anchor-pricing provenance, six observations and rate estimates verified")
    else:
        raise SystemExit("usage: python3 check_prices.py [--print]")

