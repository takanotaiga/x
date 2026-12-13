#!/usr/bin/env python3
"""Compare measured candidate points to lossy control frontiers, without extrapolation."""
import argparse
import json
from pathlib import Path

from combine import read_report
from compare import estimate, frontier


def match(candidate, control, metric):
    """Estimate control bytes at one observed candidate quality, not vice versa."""
    curve = frontier(control, metric)
    value = candidate[metric]
    limits = {"target": value, "measured_range": [curve[0][0], curve[-1][0]]}
    if not curve[0][0] <= value <= curve[-1][0]:
        return {**limits, "status": "unbracketed"}
    measured = next((n for q, n in curve if q == value), None)
    size = measured if measured is not None else estimate(curve, value)
    return {**limits, "status": "measured" if measured is not None else "interpolated",
            "control_bytes": size, "x_rate_delta_pct": 100 * (candidate["bytes"] / size - 1)}


def dominates(a, b, metrics):
    """Non-increasing bytes, non-decreasing scores, at least one strict inequality."""
    return (a["bytes"] <= b["bytes"] and all(a[m] >= b[m] for m in metrics)
            and (a["bytes"] < b["bytes"] or any(a[m] > b[m] for m in metrics)))


def compare_reports(paths):
    # Separate profiles remain distinct. In particular never splice an encoder's
    # one-thread/short-lookahead ladder into its standard-lookahead ladder.
    groups = {}
    common = None
    for path in paths:
        report = read_report(path)
        cfg = report["config"]
        if cfg.get("lossless"):
            raise ValueError("only lossy runs can be matched by quality")
        required = {k: cfg.get(k) for k in ("source", "vmaf_model", "vmaf_sha256")}
        if common is None:
            common = required
        elif required != common:
            raise ValueError("different source, interval, normalization or quality model")
        for point in report["points"]:
            c = point["encoder"]
            settings = {k: v for k, v in cfg.items() if k not in common}
            if c == "x":
                settings["codec_sha256"] = report["codec_sha256"]
                for key in ("cpp_sha256", "global_motion_sha256", "candidate_source_commit",
                            "base_codec_sha256", "base_cpp_sha256", "base_source_commit"):
                    if key in report:
                        settings[key] = report[key]
            group = groups.setdefault(c, {"config": settings, "points": []})
            if group["config"] != settings:
                raise ValueError(f"mixed settings for {c}")
            if any(p["q"] == point["q"] for p in group["points"]):
                raise ValueError(f"duplicate {c} operating point")
            group["points"].append(point)
    if "x" not in groups or len(groups) < 2:
        raise ValueError("a candidate and at least one control are required")
    metrics = ["psnr", "ssim"] + (["vmaf"] if common["vmaf_model"] else [])
    comparisons = []
    for x in groups["x"]["points"]:
        controls = {}
        for c, group in groups.items():
            if c == "x":
                continue
            points = group["points"]
            controls[c] = {
                "by_metric": {m: match(x, points, m) for m in metrics},
                "control_q_dominating_x": [p["q"] for p in points if dominates(p, x, metrics)],
                "control_q_dominated_by_x": [p["q"] for p in points if dominates(x, p, metrics)],
            }
        comparisons.append({"x_q": x["q"], "x_bytes": x["bytes"], "controls": controls})
    return {**common, "runs": groups, "comparisons": comparisons,
            "method": "Each X point is measured. Independent per-metric log-byte interpolation "
                      "only within each control's observed Pareto frontier. A negative X delta "
                      "means fewer bytes. Dominance tests use only measured bytes and ALL aggregate "
                      "scores jointly, not interpolated estimates. This is not a BD-rate."}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("runs", type=Path, nargs="+", help="rd.py directories or reports")
    args = parser.parse_args()
    print(json.dumps(compare_reports(args.runs), indent=2, allow_nan=False))


if __name__ == "__main__":
    main()
