#!/usr/bin/env python3
"""Interpolate candidate bytes at each *measured* control quality.

Each score is matched independently; never extrapolate or calculate an
integrated rate difference from a single control point.
"""
import argparse
import json
from pathlib import Path

from compare import estimate, frontier
from pairwise_near import pairwise


def target(candidate, control, metric):
    curve = frontier(candidate, metric)
    score = control[metric]
    if len(curve) < 2:
        return {"status": "no candidate interval"}
    if score < curve[0][0] or score > curve[-1][0]:
        return {"status": "outside candidate interval"}
    size = estimate(curve, score)
    return {"control_quality": score, "estimated_x_bytes": size,
            "estimated_delta_pct": 100 * (size / control["bytes"] - 1)}


def targets(near, extra):
    # Require identical source, cadence, metric model and control settings.
    meta = pairwise(near, extra)
    points = near["points"] + extra["points"]
    x = [p for p in points if p["encoder"] == "x"]
    metrics = ["psnr", "ssim"] + (["vmaf"] if near["config"]["vmaf_model"] else [])
    rows = []
    for p in points:
        if p["encoder"] == "x":
            continue
        row = {"control": p["encoder"], "q": p["q"], "measured_control_bytes": p["bytes"]}
        row["estimates"] = {m: target(x, p, m) for m in metrics}
        rows.append(row)
    return {"mode": meta["mode"], "raw_sha256": meta["raw_sha256"],
            "method": "Log-linear interpolation at individual control scores, not simultaneous matches.",
            "points": rows}


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("near", type=Path)
    p.add_argument("extra", type=Path)
    a = p.parse_args()
    data = targets(json.loads(a.near.read_text()), json.loads(a.extra.read_text()))
    print(json.dumps(data, indent=2, allow_nan=False))


if __name__ == "__main__":
    main()
