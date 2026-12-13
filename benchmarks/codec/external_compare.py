#!/usr/bin/env python3
"""Compare one candidate to an external lossy ladder on the same decoded input."""
import argparse
import json
import math
from pathlib import Path

from combine import check_hash, read_report
from external import commands
from pairwise_near import compare_metric


def compare_external(candidate, reference):
    cfg, control = candidate["config"], reference["config"]
    for key in ("source", "vmaf_model", "vmaf_sha256"):
        if cfg[key] != control[key]:
            raise ValueError(f"mismatch in {key}")
    if cfg.get("lossless") or control.get("lossless"):
        raise ValueError("expected two finite-quality ladders")
    codec = control["encoder"]
    if codec not in ("vvc", "av2"):
        raise ValueError("unexpected external reference")
    metrics = ["psnr", "ssim"] + (["vmaf"] if cfg["vmaf_model"] else [])
    x = [p for p in candidate["points"] if p["encoder"] == "x"]
    r = reference["points"]
    for name, group in (("x", x), (codec, r)):
        if not group or len(set(p["q"] for p in group)) != len(group):
            raise ValueError("empty or duplicate ladder")
        for p in group:
            if (p["encoder"] != name or p["q"] is None or p.get("lossless")
                    or p["bytes"] <= 0 or not all(math.isfinite(p[m]) for m in metrics)):
                raise ValueError("invalid operating point")
            check_hash(p["encoded_sha256"])
            check_hash(p["decoded_sha256"])
    decoder = "ffmpeg" if "ffmpeg" in control["binary_sha256"] else "reference"
    for p in r:
        enc, dec = commands(codec, cfg["source"], p["q"], control["preset"], control["preset"],
                            control["threads"], decoder)
        if enc != p["encode"] or dec != p["decode"]:
            raise ValueError("external tool configuration differs from recorded command")
        for tool in (enc[0], dec[0]):
            check_hash(control["binary_sha256"][tool])

    def dominates(a, b):
        return a["bytes"] < b["bytes"] and all(a[m] >= b[m] for m in metrics)

    pairs = []
    for a in x:
        for b in r:
            if dominates(a, b) or dominates(b, a):
                pairs.append({"x_q": a["q"], "reference_q": b["q"],
                              "smaller_with_no_lower_scores": "x" if dominates(a, b) else codec,
                              "x_size_delta_pct": 100 * (a["bytes"] / b["bytes"] - 1)})
    return {"raw_sha256": cfg["source"]["raw_sha256"], "x_mode": cfg.get("x_mode", "encode"),
            "x_binary_sha256": candidate["codec_sha256"], "reference": codec,
            "encoder_version": control["encoder_version"], "reference_preset": control["preset"],
            "reference_threads": control["threads"],
            "metrics": {m: compare_metric(x, r, m) for m in metrics},
            "measured_pairs": pairs,
            "note": "Metric-specific average log-rate changes over shared measured intervals only. "
                    "The measured pairs compare actual encodes, not interpolated equal-quality points. "
                    "Thread counts and preset names refer to the external reference only."}


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("candidate", type=Path)
    p.add_argument("external", type=Path)
    args = p.parse_args()
    result = compare_external(read_report(args.candidate), json.loads(args.external.read_text()))
    print(json.dumps(result, indent=2, allow_nan=False))


if __name__ == "__main__":
    main()
