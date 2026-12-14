"""Offline uvg266 v0.8.1 feasibility check. No source clip or tuning sweep."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import resource
import shutil
import subprocess
import time

WIDTH, HEIGHT, COUNT = 192, 128, 3
SIZE = WIDTH * HEIGHT * 3 // 2
REVISION = "d008a00335bf8874109b031d53606e6dd9cb88e4"
ENC = ["--preset", "medium", "--lossless", "--gop", "lp-g4d3t1",
       "--period", "0", "--threads", "0", "--owf", "0", "--no-wpp",
       "--input-format", "P420", "--input-bitdepth", "8", "--input-fps", "30/1",
       "--input-res", f"{WIDTH}x{HEIGHT}", "--frames", str(COUNT),
       "--no-psnr", "--no-info", "--hash", "none",
       "-i", "input.yuv", "-o", "encoded.vvc"]
DEC = ["-nostdin", "-hide_banner", "-loglevel", "error", "-xerror",
       "-threads", "1", "-err_detect", "explode", "-strict", "experimental",
       "-c:v", "vvc", "-f", "vvc", "-i", "encoded.vvc", "-map", "0:v:0",
       "-fps_mode", "passthrough", "-noautoscale", "-pix_fmt", "+yuv420p",
       "-c:v", "rawvideo", "-threads", "1", "-f", "rawvideo", "decoded.yuv"]


def picture(t):
    # A translated modular field plus a moving pane. All three planes vary.
    buf = bytearray()
    for plane, step in enumerate((1, 2, 2)):
        for y in range(HEIGHT // step):
            for x in range(WIDTH // step):
                a, b = step*x - 4*t, step*y - 2*t
                z = (a + 2*b + plane*43 + 19*((a//16) ^ (b//16))) % 197
                if 36 <= a < 83 and 32 <= b < 91:
                    z = (11*a + 7*b + 3*t + 17*plane) % 217
                buf.append(16 + z)
    assert len(buf) == SIZE
    return bytes(buf)


def sha(data):
    return hashlib.sha256(data).hexdigest()


def record(buf):
    return dict(length=len(buf), sha256=sha(buf),
                frames=[sha(buf[i:i+SIZE]) for i in range(0, len(buf)-SIZE+1, SIZE)])


def guard():
    cpu, = os.sched_getaffinity(0)

    def ticks():
        line = next(x for x in Path("/proc/stat").read_text().splitlines()
                    if x.startswith(f"cpu{cpu} "))
        t = [int(x) for x in line.split()[1:9]]
        return t[3], sum(t)
    i, a = ticks()
    time.sleep(2)
    j, b = ticks()
    if (j-i)/max(b-a, 1) < 0.90:
        raise RuntimeError("pin one idle CPU before starting")


def call(work, name, args):
    start = time.monotonic()
    try:
        p = subprocess.run(args, cwd=work, stdin=subprocess.DEVNULL,
                           capture_output=True, timeout=120)
        code, out, err = p.returncode, p.stdout, p.stderr
    except subprocess.TimeoutExpired as e:
        code, out, err = "timeout", e.stdout or b"", e.stderr or b""
    (work / (name + ".stdout")).write_bytes(out)
    (work / (name + ".stderr")).write_bytes(err)
    return dict(exit=code, elapsed_s=round(time.monotonic()-start, 4))


def execute(encoder, work):
    guard()
    work.mkdir(mode=0o700)
    ff = Path(shutil.which("ffmpeg")).resolve()
    probe = Path(shutil.which("ffprobe")).resolve()
    pin = subprocess.check_output([ff, "-version"], text=True).splitlines()[0]
    source = b"".join(map(picture, range(COUNT)))
    (work/"input.yuv").write_bytes(source)
    info = dict(revision=REVISION, encoder_sha256=sha(encoder.read_bytes()),
                ffmpeg=pin, ffmpeg_sha256=sha(ff.read_bytes()),
                ffprobe_sha256=sha(probe.read_bytes()), encoder_args=ENC,
                decoder_args=DEC, source=record(source), exact=False)
    info["encode"] = call(work, "encoder", [encoder, *ENC])
    if info["encode"]["exit"] != 0:
        return info
    lines = (work/"encoder.stderr").read_text(errors="replace").splitlines()
    info["encoder_pictures"] = []
    for line in lines:
        m = re.match(r"POC\s+(\d+).*?\(([IBP])-frame\).*?(?:\[L0 ([\d ]*)\] \[L1 ([\d ]*)\])?$", line)
        if m:
            info["encoder_pictures"].append(dict(poc=int(m[1]), kind=m[2],
                lists=[list(map(int, (s or "").split())) for s in (m[3], m[4])]))
    info["stream_sha256"] = sha((work/"encoded.vvc").read_bytes())
    info["decode"] = call(work, "decoder", [ff, *DEC])
    info["probe"] = call(work, "probe", [probe, "-v", "error", "-threads", "1",
                         "-f", "vvc", "-show_frames", "-show_entries",
                         "frame=width,height,pix_fmt,pict_type", "-of", "json", "encoded.vvc"])
    info["trace"] = call(work, "trace", [ff, "-nostdin", "-hide_banner", "-loglevel",
                         "verbose", "-threads", "1", "-f", "vvc", "-i", "encoded.vvc",
                         "-map", "0:v:0", "-c:v", "copy", "-bsf:v", "trace_headers",
                         "-f", "null", "-"])
    meta = (work/"probe.stdout").read_bytes()
    info["decoded_pictures"] = json.loads(meta).get("frames", []) if meta.strip() else []
    result = work/"decoded.yuv"
    out = result.read_bytes() if result.exists() else b""
    info["decoded"] = record(out)
    frames = info["decoded_pictures"]
    correct_layout = len(frames) == COUNT and all(
        (f.get("width"), f.get("height"), f.get("pix_fmt")) == (WIDTH, HEIGHT, "yuv420p")
        for f in frames)
    info["exact"] = bool(correct_layout and out == source and
                         info["decode"]["exit"] == info["probe"]["exit"] == 0 and
                         not (work/"decoder.stderr").read_bytes().strip() and
                         not (work/"probe.stderr").read_bytes().strip())
    if len(out) == len(source):
        info["differing_samples"] = [sum(x!=y for x,y in zip(source[i:i+SIZE], out[i:i+SIZE]))
                                    for i in range(0, len(out), SIZE)]
    return info


if __name__ == "__main__":
    p = argparse.ArgumentParser()
    p.add_argument("encoder", type=Path)
    p.add_argument("work", type=Path)
    a = p.parse_args()
    resource.setrlimit(resource.RLIMIT_AS, (4<<30, 4<<30))
    resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
    res = execute(a.encoder.resolve(), a.work.resolve())
    (a.work/"result.json").write_text(json.dumps(res, indent=2)+"\n")
    print("exact:", res["exact"])
    raise SystemExit(0 if res["exact"] else 1)
