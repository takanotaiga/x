#!/usr/bin/env python3
"""Pairwise, metric-specific log-rate estimates for near and extra.py records.

These estimates use only common positive-width measured intervals. A direct
comparison of two measured points is not an interpolated equal-quality claim.
"""
import argparse
import json
import math
from pathlib import Path

from compare import estimate, frontier
from extra import options
from rd import PROFILES


def compare_metric(candidate, control, metric):
    x, r = [frontier(group, metric) for group in (candidate, control)]
    lo = max(x[0][0], r[0][0])
    hi = min(x[-1][0], r[-1][0])
    if hi <= lo:
        return {"status": "no shared interval"}
    knots = sorted({lo, hi} | {v for v, _ in x + r if lo < v < hi})
    log_ratios = [math.log(estimate(x, q) / estimate(r, q)) for q in knots]
    area = sum((b - a) * (i + j) / 2 for a, b, i, j in
               zip(knots, knots[1:], log_ratios, log_ratios[1:]))
    return {"range": [lo, hi], "x_rate_delta_pct": 100 * math.expm1(area / (hi - lo))}


def pairwise(near, extra):
    cfg = near["config"]
    if cfg.get("x_mode") not in ("encode-near", "encode-near-mix"):
        raise ValueError("expected a bounded-error run")
    if extra["config"].get("lossless") or cfg.get("lossless"):
        raise ValueError("cannot mix exact and lossy records")
    for key in ("source", "vmaf_model", "vmaf_sha256", "single_thread"):
        if key not in cfg or cfg[key] != extra["config"].get(key):
            raise ValueError("different " + key)
    if not cfg["single_thread"] or list(PROFILES[cfg["profile"]]) != cfg["presets"]:
        raise ValueError("unexpected preset or thread count")
    if any(p["encoder"] not in {"x", "aom", "hevc"} for p in near["points"]):
        raise ValueError("unexpected near control")
    for p in extra["points"]:
        if (p["encoder"] not in {"x264", "vp9"} or p["q"] is None
                or p["options"] != options(p["encoder"], p["q"])):
            raise ValueError("inconsistent additional control settings")
    metrics = ["psnr", "ssim"] + (["vmaf"] if cfg["vmaf_model"] else [])
    groups = {}
    seen = set()
    for p in near["points"] + extra["points"]:
        codec, q = p["encoder"], p["q"]
        if codec not in {"x", "hevc", "aom", "x264", "vp9"} or (codec, q) in seen:
            raise ValueError("unexpected or duplicate operating point")
        seen.add((codec, q))
        if p.get("lossless") or q is None or (p["bytes"] <= 0 or
                not all(math.isfinite(p[m]) for m in metrics)):
            raise ValueError("invalid operating point")
        groups.setdefault(codec, []).append(p)
    x = groups.pop("x")
    return {
        "mode": cfg["x_mode"],
        "raw_sha256": cfg["source"]["raw_sha256"],
        "near_profile": cfg["profile"],
        "method": "Pairwise mean log-rate deltas. Ranges can differ by metric and control.",
        "comparisons": {
            c: {m: compare_metric(x, control, m) for m in metrics}
            for c, control in sorted(groups.items())
        },
    }


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("near", type=Path)
    p.add_argument("extra", type=Path)
    a = p.parse_args()
    data = pairwise(json.loads(a.near.read_text()), json.loads(a.extra.read_text()))
    print(json.dumps(data, indent=2, allow_nan=False))


if __name__ == "__main__":
    main()
