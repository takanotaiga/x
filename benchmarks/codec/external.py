#!/usr/bin/env python3
"""Standalone VVC / AV2 reference encoder controls on the rd.py I420 input."""
import argparse
import json
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import time

from rd import FF, MAP, OUTPUT, ladder, prepare, put, quality, run, sha


def commands(codec, meta, q, preset, speed, threads, decoder):
    """Portable placeholders: the result never contains private input paths."""
    w, h, n, fps = (meta[k] for k in ("width", "height", "frames", "fps"))
    if codec == "vvc":
        if q is None:
            raise ValueError("VVenC QP 0 is not an exact mode")
        enc = ["vvencapp", "-i", "INPUT", "-s", f"{w}x{h}", "-c", "yuv420",
               "--internal-bitdepth", "8", "--fps", fps, "-f", str(n), "--preset", preset,
               "-q", str(q), "-t", str(threads), "-o", "STREAM"]
        if decoder == "ffmpeg":
            dec = FF + ["-f", "vvc", "-i", "STREAM"] + MAP + OUTPUT
            dec += ["-threads", "1", "-f", "rawvideo", "-n", "OUTPUT"]
        else:
            dec = ["vvdecapp", "-b", "STREAM", "-t", str(threads), "-o", "OUTPUT"]
    elif codec == "av2":
        if decoder != "reference":
            raise ValueError("AV2 requires the reference decoder")
        enc = ["avmenc", "--codec=av2", "--i420", f"--width={w}", f"--height={h}",
               f"--fps={fps}", f"--limit={n}", "--input-bit-depth=8", "--bit-depth=8",
               "--passes=1", f"--threads={threads}", f"--cpu-used={speed}", "--end-usage=q",
               f"--qp={q or 0}", "--obu", "--disable-warning-prompt"]
        if q is None:
            enc += ["--lossless=1"]
        enc += ["-o", "STREAM", "INPUT"]
        dec = ["avmdec", "--i420", "--output-bit-depth=8", f"--threads={threads}",
               "-o", "OUTPUT", "STREAM"]
    else:
        raise ValueError("unknown codec")
    return enc, dec


def invoke(argv, paths):
    start = time.monotonic()
    subprocess.run([paths.get(t, t) for t in argv], check=True, stdout=subprocess.DEVNULL)
    return round(time.monotonic() - start, 6)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("input", type=Path)
    p.add_argument("out", type=Path)
    p.add_argument("--bin-dir", required=True, type=Path)
    p.add_argument("--codec", choices=("vvc", "av2"), required=True)
    p.add_argument("--preset", choices=("faster", "fast", "medium", "slow", "slower"), default="medium")
    p.add_argument("--cpu-used", type=int, default=9)
    p.add_argument("--threads", type=int, default=2)
    p.add_argument("--decoder", choices=("ffmpeg", "reference"), default="reference")
    p.add_argument("--frames", type=int)
    geom = p.add_mutually_exclusive_group()
    geom.add_argument("--crop", help="W:H:X:Y on even I420 coordinates")
    geom.add_argument("--size", help="WxH Lanczos pilot")
    p.add_argument("--vmaf-bin", type=Path)
    mode = p.add_mutually_exclusive_group(required=True)
    mode.add_argument("--q", type=ladder, help="encoder-specific QP ladder")
    mode.add_argument("--lossless", action="store_true")
    a = p.parse_args()
    if a.lossless and (a.vmaf_bin or a.codec != "av2"):
        p.error("only AV2 is eligible for a lossless test; do not combine with VMAF")
    if a.codec == "av2" and a.decoder == "ffmpeg":
        p.error("AV2 requires avmdec")
    if a.threads < 1 or (a.q and not all((0 <= q <= 63 if a.codec == "vvc" else 1 <= q <= 255) for q in a.q)):
        p.error("invalid thread count or QP")
    out = a.out.resolve()
    out.mkdir(parents=True, exist_ok=True)
    meta = prepare(a.input.resolve(), out, size=a.size, frames=a.frames, crop=a.crop)
    raw = out / "ref.yuv"
    model = "vmaf_4k_v0.6.1" if (meta["width"], meta["height"]) == (3840, 2160) else "vmaf_v0.6.1"
    vmaf = a.vmaf_bin.resolve() if a.vmaf_bin else None
    levels = [None] if a.lossless else a.q
    enc, dec = commands(a.codec, meta, levels[0], a.preset, a.cpu_used, a.threads, a.decoder)
    paths = {name: Path(shutil.which(name)) if name == "ffmpeg" else (a.bin_dir / name).resolve()
             for name in (enc[0], dec[0])}
    digests = {name: sha(path) for name, path in paths.items()}
    cfg = {"source": meta, "encoder": a.codec, "lossless": a.lossless, "binary_sha256": digests,
           "preset": a.preset if a.codec == "vvc" else a.cpu_used, "threads": a.threads,
           "vmaf_model": model if vmaf else None, "vmaf_sha256": sha(vmaf) if vmaf else None}
    if a.codec == "vvc":
        cfg["encoder_version"] = run([paths["vvencapp"], "--version"]).strip()
    else:
        for role, app in (("encoder", "avmenc"), ("decoder", "avmdec")):
            help_text = subprocess.run([paths[app], "--help"], text=True, stdout=subprocess.PIPE,
                                       stderr=subprocess.STDOUT, check=False).stdout
            ident = re.search(r"AOMedia Project AV2 (?:Encoder|Decoder) v[0-9.]+", help_text)
            if not ident:
                raise ValueError(f"unknown AVM version for {app}")
            cfg[role + "_version"] = ident[0]
    dest = out / "external.json"
    data = json.loads(dest.read_text()) if dest.exists() else {"config": cfg, "points": []}
    if data["config"] != cfg:
        p.error("settings or toolchain changed; choose a fresh output directory")
    for q in levels:
        enc, dec = commands(a.codec, meta, q, a.preset, a.cpu_used, a.threads, a.decoder)
        suffix = "vvc" if a.codec == "vvc" else "obu"
        path = out / f"{a.codec}-{'exact' if q is None else q}.{suffix}"
        old = next((r for r in data["points"] if r["q"] == q), None)
        if old:
            if old["encoded_sha256"] != sha(path) or enc != old["encode"] or dec != old["decode"]:
                raise ValueError("stream or options changed")
            continue
        if path.exists():
            raise FileExistsError(f"untracked stream {path.name}")
        print(f"Encoding {path.name}", flush=True)
        with tempfile.TemporaryDirectory(dir=out) as tmp:
            stream = Path(tmp) / path.name
            decoded = Path(tmp) / "decoded.yuv"
            files = {**paths, "INPUT": raw, "STREAM": stream, "OUTPUT": decoded}
            enc_s = invoke(enc, files)
            if a.codec == "vvc":
                # A 10-bit decode would require an explicit reduction policy.
                fmt = run(["ffprobe", "-v", "error", "-f", "vvc", "-i", stream, "-select_streams", "v:0",
                           "-show_entries", "stream=pix_fmt", "-of", "csv=p=0"]).strip()
                if fmt != "yuv420p":
                    raise ValueError(f"unexpected VVC pixel format {fmt!r}")
            dec_s = invoke(dec, files)
            if not stream.stat().st_size or decoded.stat().st_size != raw.stat().st_size:
                raise ValueError("empty stream or decoded frame count mismatch")
            digest = sha(decoded)
            if a.lossless:
                if digest != meta["raw_sha256"]:
                    raise ValueError("requested lossless but decode differs from input")
                scores = {"lossless": True}
            else:
                scores = quality(meta, raw, decoded, vmaf, model, single_thread=True)
            point = {"encoder": a.codec, "q": q, "bytes": stream.stat().st_size,
                     "encode": enc, "decode": dec, "encoded_sha256": sha(stream), "decoded_sha256": digest,
                     "encode_s": enc_s, "decode_s": dec_s, **scores}
            stream.replace(path)
        data["points"].append(point)
        put(dest, data)
        print(json.dumps(point, allow_nan=False), flush=True)


if __name__ == "__main__":
    main()
