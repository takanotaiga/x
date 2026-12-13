#!/usr/bin/env python3
"""Verify archived size/quality reports or combine separate, comparable rd.py runs."""
import argparse
from fractions import Fraction
import json
import math
from pathlib import Path
import re

from compare import compare
from rd import BEST_VERSIONS, EXPLICIT_VERSIONS, FORMATS, PROFILES, sha, valid_quantizer


def check_hash(digest):
    if not isinstance(digest, str) or not re.fullmatch("[0-9a-f]{64}", digest):
        raise ValueError("invalid SHA-256")


def check_file(path, digest, size):
    if path.stat().st_size != size or sha(path) != digest:
        raise ValueError(f"size or SHA-256 mismatch: {path.name}")


def read_report(path):
    # A directory is stronger evidence: also check the actual raw and coded files.
    folder = path if path.is_dir() else None
    doc = json.loads(((folder / "results.json") if folder else path).read_text())
    cfg = doc["config"]
    src = cfg["source"]
    check_hash(src["source_sha256"])
    check_hash(src["raw_sha256"])
    n, w, h = (src[k] for k in ("frames", "width", "height"))
    if min(n, w, h) < 1 or w % 2 or h % 2:
        raise ValueError("invalid I420 dimensions or length")
    if n > 1 and Fraction(src["stream"]["time_base"]) * src["pts_step"] * Fraction(src["fps"]) != 1:
        raise ValueError("timestamp cadence does not match stated frame rate")
    if cfg.get("aom_lag_frames", 35) not in (16, 35):
        raise ValueError("unexpected AV1 lookahead")
    if list(PROFILES[cfg["profile"]]) != cfg["presets"]:
        raise ValueError("unexpected reference presets")
    if folder:
        check_file(folder / "ref.yuv", src["raw_sha256"], w * h * 3 // 2 * n)
    exact = cfg.get("lossless", False)
    mode = cfg.get("x_mode")
    near = mode in ("encode-near", "encode-near-mix")
    expected_version = {None: None, "encode-best": None, "refine": 12, **EXPLICIT_VERSIONS}
    if mode == "repack":
        if cfg.get("base_version") not in (11, 12):
            raise ValueError("unexpected repack base version")
        expected_version["repack"] = cfg["base_version"] + 2
    if mode not in expected_version or (mode is not None and (mode in ("encode-mix", "encode-compact", "encode-best")) != exact):
        raise ValueError("unknown or contradictory X mode")
    version = expected_version[mode]
    if (version not in (None, 6) or "x_version" in cfg) and cfg.get("x_version") != version:
        raise ValueError("X mode/version mismatch")
    if cfg["vmaf_model"]:
        check_hash(cfg["vmaf_sha256"])
    if exact and cfg["vmaf_model"]:
        raise ValueError("cannot mix exact and lossy metrics")
    for p in doc["points"]:
        c, q = p["encoder"], p["q"]
        if c not in FORMATS or type(p["bytes"]) is not int or p["bytes"] <= 0:
            raise ValueError("invalid encoder or size")
        if not valid_quantizer(c, q, lossless=exact, near=near):
            raise ValueError("quantizer outside selected profile")
        if c == "x":
            check_hash(doc["codec_sha256"])
            if mode in ("refine", "repack"):
                check_hash(doc.get("base_codec_sha256"))
                check_hash(p.get("base_encoded_sha256"))
                if mode == "repack":
                    if (p.get("recovered_sha256") != p["base_encoded_sha256"]
                            or p.get("base_decoded_sha256") != p["decoded_sha256"]):
                        raise ValueError("repack did not preserve stream or reconstruction")
                stage = "refine_s" if mode == "refine" else "repack_s"
                times = [p.get(k) for k in ("base_encode_s", stage, "encode_s")]
                if (type(p.get("base_bytes")) is not int or p["base_bytes"] <= 0
                        or not all(isinstance(t, (float, int)) and math.isfinite(t) and t >= 0 for t in times)
                        or abs(times[0] + times[1] - times[2]) > 1e-5):
                    raise ValueError("invalid two-stage provenance or total time")
            actual = version
            if mode == "encode-best":
                actual = p.get("selected_version")
                if type(actual) is not int or actual not in BEST_VERSIONS:
                    raise ValueError("unknown whole-stream lossless selection")
            elif "selected_version" in p:
                raise ValueError("unexpected whole-stream selection")
            if folder and actual is not None:
                from near_audit import read_header
                if read_header(folder / f"x-{q}.x") != (actual, w, h, n, q):
                    raise ValueError("X header mismatch")
            if near:
                frames = p["frame_audit"]
                if ([f["frame"] for f in frames] != list(range(n))
                        or not all(0 <= f["peak"] <= q for f in frames)
                        or max(f["peak"] for f in frames) != p["peak_absolute_sample_error"]):
                    raise ValueError("invalid bounded-error frame audit")
                total = sum(f["sse"] for f in frames)
                if total <= 0 or abs(10 * math.log10(255**2 * w * h * 1.5 * n / total) - p["psnr"]) > 1e-6:
                    raise ValueError("SSE disagrees with bounded-error PSNR")
        check_hash(p["encoded_sha256"])
        check_hash(p["decoded_sha256"])
        if folder:
            check_file(folder / f"{c}-{q}.{FORMATS[c]}", p["encoded_sha256"], p["bytes"])
        if p.get("lossless", False) != exact or ("vmaf" in p) != bool(cfg["vmaf_model"]):
            raise ValueError("inconsistent metrics")
        if exact:
            if p["decoded_sha256"] != src["raw_sha256"]:
                raise ValueError("lossless decode differs from reference")
        elif not all(math.isfinite(p[k]) for k in ("psnr_y", "psnr", "ssim_y", "ssim", *(["vmaf"] if cfg["vmaf_model"] else []))):
            raise ValueError("non-finite quality")
    if not doc["points"]:
        raise ValueError("no measurements")
    return doc


def combine(paths):
    result = {"points": []}
    seen = set()
    for path in paths:
        doc = read_report(path)
        if result.setdefault("config", doc["config"]) != doc["config"]:
            raise ValueError("different sources, profiles or quality settings")
        for p in doc["points"]:
            key = (p["encoder"], p["q"])
            if key in seen:
                raise ValueError(f"duplicate measurement {key}")
            seen.add(key)
            if p["encoder"] == "x":
                if result.setdefault("codec_sha256", doc["codec_sha256"]) != doc["codec_sha256"]:
                    raise ValueError("different X executables")
                if doc["config"].get("x_mode") in ("refine", "repack"):
                    digest = doc["base_codec_sha256"]
                    if result.setdefault("base_codec_sha256", digest) != digest:
                        raise ValueError("different base executables")
            result["points"].append(p)
    result["comparison"] = compare(result["points"])
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("runs", nargs="+", type=Path, help="run directories or JSON reports")
    args = parser.parse_args()
    print(json.dumps(combine(args.runs), indent=2, allow_nan=False))


if __name__ == "__main__":
    main()
