#!/usr/bin/env python3
"""Standalone controls for the same decoded I420 source as rd.py."""
import argparse
import json
from pathlib import Path
import re
import subprocess
import tempfile
import time

from rd import FF, MAP, OUTPUT, ladder, prepare, put, quality, raw_input, run, sha


FORMATS = {"x264": ("h264", "h264"), "vp9": ("ivf", "ivf"), "ffv1": ("matroska", "mkv")}


def version(codec):
    if codec == "ffv1":
        return next(v for v in run(["ffmpeg", "-version"]).splitlines() if v.startswith("libavcodec"))
    cmd = ["ffmpeg", "-nostdin", "-f", "lavfi", "-i", "color=s=64x64:r=1", "-frames:v", "1",
           "-c:v", "libx264" if codec == "x264" else "libvpx-vp9", "-threads", "1",
           "-f", "h264" if codec == "x264" else "ivf", "-"]
    sample = subprocess.run(cmd, capture_output=True, check=True)
    if codec == "x264":
        match = re.search(rb"x264 - (core [^\x00]+?) - H.264", sample.stdout)
    else:
        match = re.search(rb"\[libvpx-vp9 [^\]]+\] (v[0-9.]+)", sample.stderr)
    if not match:
        raise ValueError("could not determine linked encoder version")
    return match[1].decode()


def options(codec, q):
    if codec == "x264":
        rate = ["-qp", "0"] if q is None else ["-crf", str(q)]
        # Exclude the optional encoder-info SEI; retain SPS/PPS and all slices.
        return ["-c:v", "libx264", "-preset", "veryslow", "-threads", "1", *rate,
                "-bsf:v", "filter_units=remove_types=6"]
    if codec == "vp9":
        rate = ["-lossless", "1"] if q is None else ["-crf", str(q)]
        return ["-c:v", "libvpx-vp9", "-threads", "1", "-deadline", "good", "-cpu-used", "1",
                "-row-mt", "0", "-lag-in-frames", "25", "-b:v", "0", *rate]
    if codec != "ffv1" or q is not None:
        raise ValueError("unknown control or lossy FFV1")
    return ["-c:v", "ffv1", "-threads", "1", "-level", "3", "-coder", "2",
            "-context", "1", "-g", "120", "-slices", "4", "-slicecrc", "1"]


def accounting(codec, path, meta):
    fmt = FORMATS[codec][0]
    doc = json.loads(run(["ffprobe", "-v", "error", "-f", fmt, "-i", path, "-select_streams", "v:0",
                          "-show_entries", "stream=codec_name,width,height,extradata_size:packet=size", "-of", "json"]))
    stream, = doc["streams"]
    if (stream["width"], stream["height"]) != (meta["width"], meta["height"]):
        raise ValueError("coded geometry changed")
    if stream["codec_name"] != {"x264": "h264", "vp9": "vp9", "ffv1": "ffv1"}[codec]:
        raise ValueError("wrong codec")
    file_bytes = path.stat().st_size
    packets = doc["packets"]
    coded = sum(int(p["size"]) for p in packets)
    # Annex B already includes all parameter sets; ffprobe can also expose
    # them as extradata. Count them exactly once. For Matroska include the
    # FFV1 Configuration Record; omit only muxing overhead.
    header = 0 if codec == "x264" else int(stream.get("extradata_size", 0))
    if codec == "x264" and coded != file_bytes:
        raise ValueError("unaccounted Annex B bytes")
    if codec == "vp9" and file_bytes != 32 + 12 * len(packets) + coded:
        raise ValueError("unexpected IVF packet accounting")
    if codec == "ffv1" and not header:
        raise ValueError("missing FFV1 configuration record")
    if not 0 < coded + header <= file_bytes:
        raise ValueError("invalid packet sizes")
    return {"bytes": coded + header, "file_bytes": file_bytes, "packets": len(packets),
            "packet_bytes": coded, "external_header_bytes": header}


def point(codec, q, meta, raw, path, vmaf=None, model=None):
    fmt = FORMATS[codec][0]
    with tempfile.TemporaryDirectory(dir=raw.parent) as tmp:
        stream = Path(tmp) / path.name
        decoded = Path(tmp) / "decoded.yuv"
        args = options(codec, q)
        start = time.monotonic()
        run(FF + raw_input(meta, raw) + MAP + OUTPUT + args + ["-map_metadata", "-1", "-f", fmt, "-n", stream])
        enc_s = time.monotonic() - start
        sizes = accounting(codec, stream, meta)
        start = time.monotonic()
        run(FF + ["-f", fmt, "-i", stream] + MAP + OUTPUT + ["-threads", "1", "-f", "rawvideo", "-n", decoded])
        dec_s = time.monotonic() - start
        digest = sha(decoded)
        if q is None:
            if digest != meta["raw_sha256"]:
                raise ValueError(f"{codec} requested lossless but did not reconstruct all bytes")
            scores = {"lossless": True}
        else:
            scores = quality(meta, raw, decoded, vmaf, model, single_thread=True)
        record = {"encoder": codec, "q": q, "options": args, "format": fmt, **sizes,
                  "file_sha256": sha(stream), "decoded_sha256": digest, **scores,
                  "encode_s": round(enc_s, 6), "decode_s": round(dec_s, 6)}
        stream.replace(path)
    return record


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("input", type=Path)
    parser.add_argument("out", type=Path)
    parser.add_argument("--codecs", nargs="+", choices=FORMATS, default=["x264", "ffv1", "vp9"])
    parser.add_argument("--frames", type=int, help="prefix pilot; default entire source")
    geom = parser.add_mutually_exclusive_group()
    geom.add_argument("--crop", help="W:H:X:Y on even I420 coordinates")
    geom.add_argument("--size", help="WxH Lanczos pilot")
    parser.add_argument("--lossless", action="store_true")
    parser.add_argument("--vmaf-bin", type=Path)
    parser.add_argument("--x264", type=ladder, default="1,6,12,18,24,30")
    parser.add_argument("--vp9", type=ladder, default="1,6,12,18,24,30")
    a = parser.parse_args()
    if a.lossless and a.vmaf_bin:
        parser.error("lossless and finite quality scores are separate tests")
    if not a.lossless:
        for codec in a.codecs:
            if codec == "ffv1":
                parser.error("for lossy runs choose --codecs x264 vp9")
            if not all(1 <= q <= {"x264": 51, "vp9": 63}[codec] for q in getattr(a, codec)):
                parser.error(f"invalid {codec} CRF")
    out = a.out.resolve()
    out.mkdir(parents=True, exist_ok=True)
    source = prepare(a.input.resolve(), out, size=a.size, frames=a.frames, crop=a.crop)
    model = "vmaf_4k_v0.6.1" if (source["width"], source["height"]) == (3840, 2160) else "vmaf_v0.6.1"
    vmaf = a.vmaf_bin.resolve() if a.vmaf_bin else None
    cfg = {"source": source, "lossless": a.lossless, "vmaf_model": model if vmaf else None,
           "vmaf_sha256": sha(vmaf) if vmaf else None, "single_thread": True}
    dest = out / "extra.json"
    doc = json.loads(dest.read_text()) if dest.exists() else {"config": cfg, "versions": {}, "points": []}
    if doc["config"] != cfg:
        parser.error("configuration changed; choose a fresh output directory")
    for codec in a.codecs:
        ident = version(codec)
        if doc["versions"].setdefault(codec, ident) != ident:
            parser.error("linked encoder version changed")
        for q in ([None] if a.lossless else getattr(a, codec)):
            path = out / f"{codec}-{'exact' if q is None else q}.{FORMATS[codec][1]}"
            old = next((p for p in doc["points"] if (p["encoder"], p["q"]) == (codec, q)), None)
            if old:
                if old["file_sha256"] != sha(path) or old["options"] != options(codec, q):
                    raise ValueError("stream or flags changed")
                continue
            if path.exists():
                raise FileExistsError(f"untracked stream {path.name}")
            print(f"Encoding {path.name}", flush=True)
            p = point(codec, q, source, out / "ref.yuv", path, vmaf, model)
            doc["points"].append(p)
            put(dest, doc)
            print(json.dumps(p, allow_nan=False), flush=True)


if __name__ == "__main__":
    main()
