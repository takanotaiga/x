#!/usr/bin/env python3
"""Run two-stage GAL12 refinement from a verified GAL11 rd.py directory."""
import argparse
import json
import os
from pathlib import Path
import tempfile
import time

from combine import check_file, read_report
from compare import compare
from near_audit import read_header
from rd import measure, put, run, sha


def verified_base(base):
    if not base.is_dir():
        raise ValueError("provide the original GAL11 run directory with source and base files")
    report = read_report(base)  # checks all raw and bitstream lengths, SHA-256 digests and GAL headers
    cfg = report["config"]
    if cfg.get("x_mode") != "encode-super" or cfg.get("x_version") != 11 or cfg.get("lossless"):
        raise ValueError("expected an explicitly measured GAL11 superblock run")
    if cfg["source"] != json.loads((base / "source.json").read_text()):
        raise ValueError("source manifest differs from GAL11 run: wrong interval or normalization")
    points = [p for p in report["points"] if p["encoder"] == "x"]
    if not points or len({p["q"] for p in points}) != len(points):
        raise ValueError("expected distinct measured GAL11 base points")
    return report, points


def refine(base, out, codec, vmaf):
    original, points = verified_base(base)
    cfg = {**original["config"], "x_mode": "refine", "x_version": 12}
    if bool(vmaf) != bool(cfg["vmaf_model"]) or (vmaf and sha(vmaf) != cfg["vmaf_sha256"]):
        raise ValueError("use the same VMAF binary as the base report, or omit it if disabled")
    source = cfg["source"]
    raw = base / "ref.yuv"
    record = {"config": cfg, "codec_sha256": sha(codec), "base_codec_sha256": original["codec_sha256"],
              "points": []}
    # A fresh sibling run shares the immutable raw reference without copying gigabytes.
    out.mkdir(parents=True, exist_ok=False)
    os.link(raw, out / "ref.yuv")
    put(out / "source.json", source)
    for p in points:
        q = p["q"]
        src = base / f"x-{q}.x"
        check_file(src, p["encoded_sha256"], p["bytes"])
        if sha(codec) != record["codec_sha256"]:
            raise ValueError("refinement executable changed")
        with tempfile.TemporaryDirectory(dir=out) as tmp:
            stream = Path(tmp) / src.name
            start = time.monotonic()
            run([codec, "refine", src, stream, raw])
            elapsed = round(time.monotonic() - start, 6)
            if read_header(stream) != (12, source["width"], source["height"], source["frames"], q):
                raise ValueError("expected a GAL12 stream matching the exact source interval and base Q")
            point = measure("x", q, source, raw, stream, codec, vmaf, cfg["vmaf_model"],
                            p["encode_s"] + elapsed, single_thread=cfg.get("single_thread", False))
            point.update(base_encoded_sha256=p["encoded_sha256"], base_bytes=p["bytes"],
                         base_encode_s=p["encode_s"], refine_s=elapsed)
            # GAL12 is self-contained: no original frames or base file go to the decoder.
            if sha(codec) != record["codec_sha256"] or (vmaf and sha(vmaf) != cfg["vmaf_sha256"]):
                raise ValueError("refinement or quality executable changed")
            check_file(src, p["encoded_sha256"], p["bytes"])
            stream.replace(out / stream.name)
            record["points"].append(point)
            print(json.dumps(point, allow_nan=False), flush=True)
    if sha(raw) != source["raw_sha256"]:
        raise ValueError("raw source changed during refinement")
    record["comparison"] = compare(record["points"])
    put(out / "results.json", record)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("base", type=Path, help="verified GAL11 --super run directory")
    parser.add_argument("out", type=Path, help="new directory on same filesystem as base")
    parser.add_argument("--xcodec", type=Path, required=True, help="binary implementing refine and decode")
    parser.add_argument("--vmaf-bin", type=Path, help="same VMAF binary as used for the base")
    a = parser.parse_args()
    refine(a.base.resolve(), a.out.resolve(), a.xcodec.resolve(), a.vmaf_bin.resolve() if a.vmaf_bin else None)


if __name__ == "__main__":
    main()
