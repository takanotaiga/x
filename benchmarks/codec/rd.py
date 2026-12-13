#!/usr/bin/env python3
"""One-source, verified decode and rate-distortion benchmark. No codec dependencies."""
import argparse
import hashlib
import json
import math
from pathlib import Path
import re
import subprocess
import tempfile
import time

from compare import compare

PROFILES = {"probe": ("fast", 7), "slow": ("slow", 3), "thorough": ("veryslow", 1)}
FORMATS = {"hevc": "hevc", "aom": "obu", "x": "x"}
FF = ["ffmpeg", "-nostdin", "-v", "error", "-xerror", "-threads", "1"]
MAP = ["-map", "0:v:0", "-an", "-sn", "-dn"]
OUTPUT = ["-fps_mode", "passthrough", "-pix_fmt", "yuv420p"]


def run(cmd):
    return subprocess.run(list(map(str, cmd)), check=True, text=True, stdout=subprocess.PIPE).stdout


def sha(path):
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def put(path, doc):
    tmp = path.with_suffix(".json.tmp")
    tmp.write_text(json.dumps(doc, indent=2, allow_nan=False) + "\n")
    tmp.replace(path)


def prepare(src, out, size=None, frames=None, crop=None):
    probe = json.loads(run(["ffprobe", "-v", "error", "-select_streams", "v:0",
                            "-show_entries", "stream=codec_name,width,height,pix_fmt,color_range,color_space,"
                            "avg_frame_rate,r_frame_rate,time_base,nb_frames:frame=best_effort_timestamp",
                            "-of", "json", src]))
    stream = probe["streams"][0]
    pts = [f["best_effort_timestamp"] for f in probe["frames"]]
    if not pts or (frames is not None and not 1 <= frames <= len(pts)):
        raise ValueError("invalid number of source frames")
    pts = pts[:frames]
    changes = {b - a for a, b in zip(pts, pts[1:])}
    if len(changes) > 1 or any(d <= 0 for d in changes):
        raise ValueError("only constant-cadence input is supported")
    w, h = map(int, size.split("x")) if size else (stream["width"], stream["height"])
    if crop:
        if size:
            raise ValueError("crop and scale are mutually exclusive")
        w, h, x, y = map(int, crop.split(":"))
        if x < 0 or y < 0 or x % 2 or y % 2 or x + w > stream["width"] or y + h > stream["height"]:
            raise ValueError("crop must be inside the source on even I420 coordinates")
    if min(w, h) < 16 or w % 2 or h % 2:
        raise ValueError("expected even dimensions of at least 16")
    raw = out / "ref.yuv"
    filters = (f"scale={w}:{h}:flags=lanczos," if size else "") + "format=yuv420p"
    if crop:
        filters = f"crop={w}:{h}:{x}:{y},format=yuv420p"
    meta = {"source_sha256": sha(src), "stream": stream, "width": w, "height": h,
            "frames": len(pts), "fps": stream["avg_frame_rate"], "filter": filters,
            "native_full_clip": not size and not crop and not frames and stream["pix_fmt"] == "yuv420p",
            "first_timestamp": pts[0], "pts_step": next(iter(changes), None),
            "ffmpeg": run(["ffmpeg", "-version"]).splitlines()[0]}
    stamp = out / "source.json"
    if stamp.exists():
        old = json.loads(stamp.read_text())
        if {**meta, "raw_sha256": sha(raw)} != old:
            raise ValueError("input/parameters changed; choose a different output directory")
        return old
    command = FF + ["-noautorotate", "-i", src] + MAP + ["-filter_threads", "1", "-vf", filters]
    if frames:
        command += ["-frames:v", frames]
    with tempfile.TemporaryDirectory(dir=out) as tmp:
        tmpref = Path(tmp) / "ref.yuv"
        run(command + OUTPUT + ["-threads", "1", "-f", "rawvideo", "-n", tmpref])
        if tmpref.stat().st_size != w * h * 3 // 2 * len(pts):
            raise ValueError("reference extraction produced an incorrect frame count")
        meta["raw_sha256"] = sha(tmpref)
        if raw.exists() and sha(raw) != meta["raw_sha256"]:
            raise ValueError("refusing to overwrite a different reference")
        tmpref.replace(raw)
    put(stamp, meta)
    return meta


def raw_input(meta, path):
    return ["-f", "rawvideo", "-pix_fmt", "yuv420p", "-s:v", f'{meta["width"]}x{meta["height"]}',
            "-framerate", meta["fps"], "-i", path]


BEST_VERSIONS = (1, 2, 4, 7, 10)
EXPLICIT_VERSIONS = {"encode-near": 6, "encode-mix": 7, "encode-near-mix": 8, "encode-rd": 9, "encode-compact": 10,
                     "encode-super": 11}


def x_mode(lossless, near, mix, partition=False, compact=False, best=False, superblock=False):
    if superblock:
        if lossless or near or mix or partition or compact or best:
            raise ValueError("superblock search is a separate lossy mode")
        return "encode-super"
    if best:
        if not lossless or near or mix or partition or compact:
            raise ValueError("best requires plain --lossless")
        return "encode-best"
    if compact:
        if not lossless or near or mix or partition:
            raise ValueError("compact requires plain --lossless")
        return "encode-compact"
    if partition:
        if lossless or near or mix:
            raise ValueError("partition search is a separate lossy mode")
        return "encode-rd"
    if (near and lossless) or (mix and not (near or lossless)):
        raise ValueError("mix requires --lossless or --near; the two are mutually exclusive")
    return ("encode-near" if near else "encode") + ("-mix" if mix else "")


def encode_command(c, q, meta, raw, bitstream, profile, codec, lossless=False, *,
                   near=False, single_thread=False, mix=False, partition=False, compact=False, best=False, superblock=False,
                   aom_lag=35):
    if c == "x":
        mode = x_mode(lossless, near, mix, partition, compact, best, superblock)
        return [codec, mode, raw, bitstream, meta["width"], meta["height"], meta["frames"], q]
    slow, speed = PROFILES[profile]
    if c == "hevc":
        # Omit optional encoder-version text from the HEVC SEI, not required headers.
        extra = "lossless=1:" if lossless else ""
        pools = "none" if single_thread else "2"
        options = ["-c:v", "libx265", "-preset", slow, "-x265-params",
                   extra + f"pools={pools}:frame-threads=1:log-level=error:info=0"]
    else:
        options = ["-c:v", "libaom-av1", "-threads", "1" if single_thread else "3", "-cpu-used", speed, "-b:v", "0",
                   "-row-mt", "1", "-lag-in-frames", str(aom_lag)]
    if not (lossless and c == "hevc"):
        options += ["-crf", q]
    return FF + raw_input(meta, raw) + MAP + OUTPUT + options + ["-f", FORMATS[c], "-n", bitstream]


def quality(meta, raw, decoded, vmaf, model, single_thread=False):
    if decoded.stat().st_size != raw.stat().st_size:
        raise ValueError("decoded frame count or geometry differs")
    graph = ("[0:v]split=2[r][s];[1:v]split=2[d][e];"
             "[d][r]psnr=shortest=1:repeatlast=0[p];[e][s]ssim=shortest=1:repeatlast=0[t]")
    cmd = ["ffmpeg", "-nostdin", "-nostats", "-hide_banner", "-xerror", "-threads", "1"]
    cmd += raw_input(meta, raw) + raw_input(meta, decoded)
    cmd += ["-filter_complex_threads", "1", "-filter_complex", graph,
            "-map", "[p]", "-map", "[t]", "-f", "null", "-"]
    msg = subprocess.run(list(map(str, cmd)), check=True, text=True, stderr=subprocess.PIPE).stderr
    psnr = re.search(r"\bPSNR y:(\S+).*? average:(\S+)", msg)
    ssim = re.search(r"\bSSIM Y:(\S+).*? All:(\S+)", msg)
    if not (psnr and ssim):
        raise ValueError("FFmpeg did not produce both metrics")
    values = {"psnr_y": float(psnr[1]), "psnr": float(psnr[2]),
              "ssim_y": float(ssim[1]), "ssim": float(ssim[2])}
    if not all(math.isfinite(v) for v in values.values()):
        raise ValueError("non-finite score; use a lossy, non-degenerate test point")
    if vmaf:
        report = decoded.with_suffix(".json")
        run([vmaf, "-r", raw, "-d", decoded, "-w", meta["width"], "-h", meta["height"],
             "-p", "420", "-b", "8", "--threads", "1" if single_thread else "2", "--json", "-m",
             "version=" + model + ":name=score", "-o", report])
        doc = json.loads(report.read_text())
        if [f["frameNum"] for f in doc["frames"]] != list(range(meta["frames"])):
            raise ValueError("VMAF did not score all frames")
        values["vmaf"] = float(doc["pooled_metrics"]["score"]["mean"])
    return values


def measure(c, q, meta, raw, bitstream, codec, vmaf, model, seconds, lossless=False, *,
            near=False, single_thread=False, mix=False, partition=False, compact=False, best=False, superblock=False):
    with tempfile.TemporaryDirectory(dir=raw.parent) as tmp:
        decoded = Path(tmp) / "decoded.yuv"
        if c == "x":
            if near or mix or partition or compact or best or superblock:
                from near_audit import read_header
                mode = x_mode(lossless, near, mix, partition, compact, best, superblock)
                header = read_header(bitstream)
                version = header[0] if best else EXPLICIT_VERSIONS[mode]
                if best and version not in BEST_VERSIONS:
                    raise ValueError("unexpected GAL profile selected by best")
                geometry = meta["width"], meta["height"], meta["frames"], q
                if header != (version, *geometry):
                    raise ValueError("GAL header does not match requested mode, dimensions or bound")
            command = [codec, "decode", bitstream, decoded]
        else:
            command = FF + ["-f", FORMATS[c], "-i", bitstream] + MAP + OUTPUT
            command += ["-threads", "1", "-f", "rawvideo", "-n", decoded]
        start = time.monotonic()
        run(command)
        elapsed = time.monotonic() - start
        if bitstream.stat().st_size == 0:
            raise ValueError("empty bitstream")
        decoded_sha = sha(decoded)
        if lossless:
            if decoded_sha != meta["raw_sha256"]:
                raise ValueError(f"{c} did not reconstruct all input bytes")
            scores = {"lossless": True}
            if c == "x" and best:
                scores["selected_version"] = version
        else:
            scores = quality(meta, raw, decoded, vmaf, model, single_thread)
            if near and c == "x":
                from near_audit import audit
                data = audit(raw, decoded, *geometry)
                if abs(data["PSNR"] - scores["psnr"]) > 1e-6:
                    raise ValueError("independent integer SSE disagrees with FFmpeg")
                scores["peak_absolute_sample_error"] = data["peak"]
                scores["frame_audit"] = [{k: f[k] for k in ("frame", "sse", "peak", "PSNR")}
                                         for f in data["frames"]]
        return {"encoder": c, "q": q, "bytes": bitstream.stat().st_size,
                "encoded_sha256": sha(bitstream), "decoded_sha256": decoded_sha,
                "encode_s": round(seconds, 6), "decode_s": round(elapsed, 6), **scores}


def valid_quantizer(c, q, *, lossless=False, near=False):
    if type(q) is not int:
        return False
    if lossless:
        return q == 0
    # x265 CRF zero is not the transform-bypass lossless option.
    lo, hi = {"hevc": (0, 51), "aom": (1, 63), "x": (1, 16 if near else 255)}[c]
    return lo <= q <= hi


def ladder(s):
    values = [int(x) for x in s.split(",")]
    if not values or len(values) != len(set(values)):
        raise argparse.ArgumentTypeError("specify distinct integers")
    return values


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("input", type=Path)
    p.add_argument("out", type=Path)
    geometry = p.add_mutually_exclusive_group()
    geometry.add_argument("--size", help="optional WxH Lanczos pilot; default native raster")
    geometry.add_argument("--crop", help="optional W:H:X:Y crop on even coordinates")
    p.add_argument("--frames", type=int, help="prefix pilot; default entire clip")
    p.add_argument("--profile", choices=PROFILES, default="slow")
    p.add_argument("--only", nargs="+", choices=FORMATS, default=["hevc", "aom", "x"])
    p.add_argument("--hevc", type=ladder, default="28,20,36,24,32", help="HEVC CRF ladder")
    p.add_argument("--aom", type=ladder, default="34,24,44,29,39", help="AV1 CRF ladder")
    p.add_argument("--x", type=ladder, help="X quantizers or, with --near, absolute error bounds")
    p.add_argument("--xcodec", type=Path)
    mode = p.add_mutually_exclusive_group()
    mode.add_argument("--lossless", action="store_true", help="ignore ladders and require the exact raw hash")
    mode.add_argument("--near", action="store_true", help="encode-near with X bounds 1..16; default 1,2")
    mode.add_argument("--partition", action="store_true", help="GAL9 lossy partition search (encode-rd)")
    mode.add_argument("--super", dest="superblock", action="store_true", help="GAL11 lossy superblocks (encode-super)")
    p.add_argument("--best", action="store_true", help="compare whole-stream profiles with --lossless")
    p.add_argument("--compact", action="store_true", help="select GAL10 with --lossless")
    p.add_argument("--mix", action="store_true", help="use GAL7 (--lossless) or GAL8 (--near)")
    p.add_argument("--single-thread", action="store_true", help="one thread for x265, libaom and VMAF")
    p.add_argument("--aom-lag", type=int, choices=(16, 35), default=35, help="AV1 lookahead in frames")
    p.add_argument("--vmaf-bin", type=Path, help="optional Netflix VMAF CLI with built-in models")
    args = p.parse_args()
    if args.best and (not args.lossless or args.mix or args.compact):
        p.error("--best requires plain --lossless")
    if args.compact and (not args.lossless or args.mix):
        p.error("--compact requires plain --lossless")
    if args.mix and not (args.lossless or args.near):
        p.error("--mix requires --lossless or --near")
    if args.x is None:
        args.x = [1, 2] if args.near else [4, 8, 12, 20, 32, 52, 80]
    if "x" in args.only and not args.xcodec:
        p.error("specify --xcodec EXECUTABLE or --only hevc aom")
    if args.lossless and args.vmaf_bin:
        p.error("use a separate lossy run for --vmaf-bin")
    for c in args.only:
        if not args.lossless and not all(valid_quantizer(c, q, near=args.near) for q in getattr(args, c)):
            p.error(f"out-of-range {c} ladder")
    out = args.out.resolve()
    out.mkdir(exist_ok=True, parents=True)
    meta = prepare(args.input.resolve(), out, args.size, args.frames, args.crop)
    raw = out / "ref.yuv"
    model = "vmaf_4k_v0.6.1" if (meta["width"], meta["height"]) == (3840, 2160) else "vmaf_v0.6.1"
    vmaf = args.vmaf_bin.resolve() if args.vmaf_bin else None
    codec = args.xcodec.resolve() if args.xcodec else None
    config = {"source": meta, "profile": args.profile, "presets": list(PROFILES[args.profile]),
              "vmaf_model": model if vmaf else None, "vmaf_sha256": sha(vmaf) if vmaf else None}
    if args.lossless:
        config["lossless"] = True
    mode_flags = {k: getattr(args, k) for k in ("near", "mix", "partition", "compact", "best", "superblock")}
    if any(mode_flags.values()):
        config["x_mode"] = x_mode(args.lossless, **mode_flags)
        if config["x_mode"] not in ("encode-near", "encode-best"):
            config["x_version"] = EXPLICIT_VERSIONS[config["x_mode"]]
    if args.single_thread:
        config["single_thread"] = True
    if args.aom_lag != 35:
        config["aom_lag_frames"] = args.aom_lag
    dest = out / "results.json"
    result = json.loads(dest.read_text()) if dest.is_file() else {"config": config, "points": []}
    if result["config"] != config:
        p.error("configuration changed, choose a fresh output directory")
    if "x" in args.only:
        digest = sha(codec)
        if result.setdefault("codec_sha256", digest) != digest:
            p.error("different X executable; choose a fresh output directory")
    mode_flags["single_thread"] = args.single_thread
    for c in args.only:
        for q in ([0] if args.lossless else getattr(args, c)):
            tag = f"{c}-{q}"
            path = out / (tag + "." + FORMATS[c])
            prior = next((v for v in result["points"] if v["encoder"] == c and v["q"] == q), None)
            if prior:
                if prior["encoded_sha256"] != sha(path):
                    raise ValueError(f"bitstream changed: {tag}")
                continue
            if path.exists():
                raise FileExistsError(f"untracked {path.name}; use a clean output directory")
            print(f"Encoding {tag}", flush=True)
            with tempfile.TemporaryDirectory(dir=out) as tmp:
                bitstream = Path(tmp) / path.name
                if c == "x" and sha(codec) != result["codec_sha256"]:
                    raise ValueError("X executable changed between points")
                command = encode_command(c, q, meta, raw, bitstream, args.profile, codec, args.lossless,
                                         aom_lag=args.aom_lag, **mode_flags)
                start = time.monotonic()
                run(command)
                point = measure(c, q, meta, raw, bitstream, codec, vmaf, model,
                                time.monotonic() - start, args.lossless,
                                **mode_flags)
                if c == "x" and sha(codec) != result["codec_sha256"]:
                    raise ValueError("X executable changed while scoring")
                bitstream.replace(path)
            result["points"].append(point)
            result["comparison"] = compare(result["points"])
            put(dest, result)
            print(json.dumps(point, allow_nan=False), flush=True)
    print(json.dumps(result["comparison"], indent=2))


if __name__ == "__main__":
    main()

