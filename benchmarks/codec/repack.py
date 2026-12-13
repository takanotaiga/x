#!/usr/bin/env python3
"""Measure a reversible GAL11/12 entropy repack and verify standalone reconstruction."""
import argparse
import json
import os
from pathlib import Path
import tempfile
import time

from combine import check_file, read_report
from compare import compare
from near_audit import read_header
from rd import put, run, sha


def timed(command):
    start = time.monotonic()
    run(command)
    return round(time.monotonic() - start, 6)


def packed_point(base, coded_bytes, coded_sha, decoded_sha, recovered_sha, repack_s, decode_s, inverse_s):
    if (base["encoded_sha256"] != recovered_sha or base["decoded_sha256"] != decoded_sha):
        raise ValueError("repack changed base stream or decoded samples")
    # Exact decoded digest equality allows reusing the measured quality without
    # recomputing rounded metrics, and without passing reference data to decode.
    scores = {k: base[k] for k in ("psnr", "psnr_y", "ssim", "ssim_y", "vmaf") if k in base}
    return {"encoder": "x", "q": base["q"], "bytes": coded_bytes, "encoded_sha256": coded_sha,
            "decoded_sha256": decoded_sha, "base_encoded_sha256": base["encoded_sha256"],
            "base_decoded_sha256": base["decoded_sha256"], "base_bytes": base["bytes"],
            "recovered_sha256": recovered_sha, "base_encode_s": base["encode_s"],
            "repack_s": repack_s, "encode_s": round(base["encode_s"] + repack_s, 6),
            "decode_s": decode_s, "inverse_s": inverse_s, **scores}


def repack(base, out, codec):
    if not base.is_dir():
        raise ValueError("provide a verified run directory, not a report alone")
    original = read_report(base)
    cfg = original["config"]
    v = cfg.get("x_version")
    if (cfg.get("x_mode"), v) not in (("encode-super", 11), ("refine", 12)):
        raise ValueError("expected a GAL11 or GAL12 base")
    src = cfg["source"]
    if src != json.loads((base / "source.json").read_text()):
        raise ValueError("base source manifest differs")
    points = [p for p in original["points"] if p["encoder"] == "x"]
    if not points or len({p["q"] for p in points}) != len(points):
        raise ValueError("expected distinct base points")
    report = {"config": {**cfg, "x_version": v + 2, "x_mode": "repack", "base_version": v},
              "codec_sha256": sha(codec), "base_codec_sha256": original["codec_sha256"], "points": []}
    out.mkdir(parents=True, exist_ok=False)
    os.link(base / "ref.yuv", out / "ref.yuv")
    put(out / "source.json", src)
    for p in points:
        q = p["q"]
        source = base / f"x-{q}.x"
        check_file(source, p["encoded_sha256"], p["bytes"])
        if sha(codec) != report["codec_sha256"]:
            raise ValueError("executable changed")
        with tempfile.TemporaryDirectory(dir=out) as scratch:
            temp = Path(scratch)
            packed, inverse, raw = temp / source.name, temp / "inverse.x", temp / "decoded.yuv"
            enc = timed([codec, "repack", source, packed])
            if read_header(packed) != (v + 2, src["width"], src["height"], src["frames"], q):
                raise ValueError("repacked header mismatches base")
            inv = timed([codec, "unpack", packed, inverse])
            recovered = sha(inverse)
            if recovered != p["encoded_sha256"] or inverse.stat().st_size != p["bytes"]:
                raise ValueError("recovered stream differs from the measured base")
            inverse.unlink()  # cannot act as decoder side information
            dec = timed([codec, "decode", packed, raw])
            if raw.stat().st_size != (base / "ref.yuv").stat().st_size:
                raise ValueError("unexpected standalone decode size")
            point = packed_point(p, packed.stat().st_size, sha(packed), sha(raw),
                                 recovered, enc, dec, inv)
            if sha(codec) != report["codec_sha256"]:
                raise ValueError("executable changed")
            packed.replace(out / packed.name)
            report["points"].append(point)
            print(json.dumps(point, allow_nan=False), flush=True)
    report["comparison"] = compare(report["points"])
    put(out / "results.json", report)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("base", type=Path, help="rd.py --super or refine.py run directory")
    parser.add_argument("out", type=Path, help="fresh directory on the same filesystem")
    parser.add_argument("--xcodec", required=True, type=Path)
    args = parser.parse_args()
    repack(args.base.resolve(), args.out.resolve(), args.xcodec.resolve())


if __name__ == "__main__":
    main()
