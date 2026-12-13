#!/usr/bin/env python3
"""Compare empirical rate/distortion frontiers. Never extrapolate."""
import argparse
import json
import math
from pathlib import Path


def frontier(points, metric):
    """Return strictly increasing (quality, size) points, removing dominated ones."""
    out = []
    for p in sorted(points, key=lambda p: (p["bytes"], -p[metric])):
        value = p[metric]
        if not math.isfinite(value) or p["bytes"] <= 0:
            raise ValueError("expected finite quality and positive size")
        if not out or value > out[-1][0]:
            out.append((value, p["bytes"]))
    return out


def estimate(curve, value):
    if len(curve) < 2 or not curve[0][0] <= value <= curve[-1][0]:
        raise ValueError("no interpolation outside measured range")
    for (a, n), (b, m) in zip(curve, curve[1:]):
        if a <= value <= b:
            return n * (m / n) ** ((value - a) / (b - a))
    raise AssertionError("invalid curve")


def compare(points):
    groups = {c: [p for p in points if p["encoder"] == c] for c in ("x", "hevc", "aom")}
    if any(not group for group in groups.values()):
        return {"status": "incomplete", "missing": [k for k, v in groups.items() if not v]}
    if any(p.get("lossless") for p in points):
        if (len(points) != 3 or not all(p.get("lossless") for p in points)
                or len({p["decoded_sha256"] for p in points}) != 1):
            raise ValueError("lossless requires three identical complete decodes")
        sizes = {p["encoder"]: p["bytes"] for p in points}
        return {"status": "lossless", "bytes": sizes,
                "x_rate_delta_pct": {c: 100 * (sizes["x"] / sizes[c] - 1) for c in ("hevc", "aom")}}
    metrics = ["psnr", "ssim"]
    if all("vmaf" in p for p in points):
        metrics.append("vmaf")
    elif any("vmaf" in p for p in points):
        raise ValueError("all encodes must have the same quality metrics")
    result = {"status": "measured", "metrics": {}, "joint_matched_points": []}
    for m in metrics:
        curves = {c: frontier(group, m) for c, group in groups.items()}
        lo = max(curve[0][0] for curve in curves.values())
        hi = min(curve[-1][0] for curve in curves.values())
        if hi <= lo:
            result["metrics"][m] = {"status": "no common interval"}
            continue
        # Integrating piecewise-linear log rates at the union of knots is exact
        # for this interpolant. This is NOT the cubic BD-rate algorithm.
        levels = sorted({lo, hi} | {v for cv in curves.values() for v, _ in cv if lo < v < hi})
        sizes = [{c: estimate(cv, v) for c, cv in curves.items()} for v in levels]
        deltas = {}
        for c in ("hevc", "aom"):
            ratios = [math.log(s["x"] / s[c]) for s in sizes]
            area = sum((b - a) * (r + t) / 2 for a, b, r, t in
                       zip(levels, levels[1:], ratios, ratios[1:]))
            deltas[c] = 100 * math.expm1(area / (hi - lo))
        result["metrics"][m] = {"range": [lo, hi], "x_rate_delta_pct": deltas,
                                 "estimated_bytes": [{"quality": v, **s} for v, s in zip(levels, sizes)]}
    # A stricter comparison: for a measured X point, find the lowest measured
    # baseline size within each baseline's tested range that matches ALL scores.
    # Report a bracket, not a claim: the intervening CRF values are unsampled.
    for x in groups["x"]:
        brackets = {}
        for c in ("hevc", "aom"):
            low = [p for p in groups[c] if any(p[m] < x[m] for m in metrics)]
            high = [p for p in groups[c] if all(p[m] >= x[m] for m in metrics)]
            if not low or not high:
                continue
            better = min(high, key=lambda p: p["bytes"])
            lower = max((p["bytes"] for p in low if p["bytes"] < better["bytes"]), default=None)
            if lower is not None:
                brackets[c] = [lower, better["bytes"]]
        if len(brackets) == 2:
            result["joint_matched_points"].append({"x_q": x["q"], "x_bytes": x["bytes"],
                                                    "baseline_brackets_bytes": brackets})
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("result", type=Path, help="one run's results.json")
    doc = json.loads(parser.parse_args().result.read_text())
    print(json.dumps(compare(doc["points"]), indent=2, allow_nan=False))


if __name__ == "__main__":
    main()

