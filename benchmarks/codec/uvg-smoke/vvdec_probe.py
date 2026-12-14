"""Check one existing stream with VVdeC; never re-encode or convert."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import resource
import subprocess
import time

SRC = "35b02796575b333a046eed4e79d575fb13d87bc59cd88b2737c179f3e0cd6ee4"
STREAM = "a0bfe15875879c057816ea73ba43425307ede6bd3e8e9a359c9084167edb4e97"
REV = "fa9cc9ddea5fa714641cc24b5904b69512f7e218"
OPTS = ["-b", "encoded.vvc", "-o", "decoded.y4m", "-t", "1", "-p", "1",
        "-eh", "0", "-fg", "0", "-v", "2"]
SIZE = 192 * 128 * 3 // 2


def digest(data):
    return hashlib.sha256(data).hexdigest()


def verify_y4m(data, src):
    header, sep, body = data.partition(b"\n")
    valid = bool(sep and re.fullmatch(br"YUV4MPEG2 W192 H128 F\d+:\d+ Ip C420", header))
    frames = []
    while valid and body.startswith(b"FRAME\n") and len(body) >= SIZE+6:
        frames.append(body[6:6+SIZE])
        body = body[6+SIZE:]
    payload = b"".join(frames)
    layout = valid and len(frames) == 3 and not body
    return dict(layout_valid=layout, counted_frames=len(frames),
                sample_sha256=digest(payload) if layout else None,
                frame_sha256=[digest(x) for x in frames],
                differing_samples=[sum(a != b for a, b in zip(f, src[i*SIZE:(i+1)*SIZE]))
                                   for i, f in enumerate(frames)] if layout else None,
                match=bool(layout and payload == src))


def guard():
    cpu, = os.sched_getaffinity(0)
    def tick():
        data = next(s for s in Path("/proc/stat").read_text().splitlines()
                    if s.startswith(f"cpu{cpu} "))
        fields = [int(a) for a in data.split()[1:9]]
        return fields[3], sum(fields)
    i, t = tick()
    time.sleep(2)
    j, u = tick()
    if (j-i)/max(1, u-t) < .9:
        raise RuntimeError("need one idle CPU")


def run(exe, original, work):
    source = (original/"input.yuv").read_bytes()
    stream = (original/"encoded.vvc").read_bytes()
    if digest(source) != SRC or digest(stream) != STREAM:
        raise ValueError("not the original input and stream")
    guard()
    work.mkdir(mode=0o700)
    (work/"encoded.vvc").write_bytes(stream)
    try:
        proc = subprocess.run([exe, *OPTS], cwd=work, stdin=subprocess.DEVNULL,
                              capture_output=True, timeout=45)
        status, stdout, stderr = proc.returncode, proc.stdout, proc.stderr
    except subprocess.TimeoutExpired as e:
        status, stdout, stderr = "timeout", e.stdout or b"", e.stderr or b""
    (work/"stdout.log").write_bytes(stdout)
    (work/"stderr.log").write_bytes(stderr)
    path = work/"decoded.y4m"
    y4m = path.read_bytes() if path.exists() else b""
    check = verify_y4m(y4m, source)
    ok = status == 0 and check["match"] and not stdout.strip() and not stderr.strip()
    record = dict(revision=REV, binary_sha256=digest(exe.read_bytes()),
                  args=OPTS, source_sha256=SRC, stream_sha256=STREAM,
                  input_frames=[digest(source[i:i+SIZE]) for i in range(0, len(source), SIZE)],
                  exit=status, diagnostics=bool(stdout.strip() or stderr.strip()),
                  y4m_bytes=len(y4m), y4m_sha256=digest(y4m),
                  validation=check, accepted=bool(ok))
    (work/"vvdec_result.json").write_text(json.dumps(record, indent=2)+"\n")
    return ok


if __name__ == "__main__":
    p = argparse.ArgumentParser()
    p.add_argument("exe", type=Path)
    p.add_argument("original", type=Path)
    p.add_argument("work", type=Path)
    a = p.parse_args()
    resource.setrlimit(resource.RLIMIT_AS, (4<<30, 4<<30))
    resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
    raise SystemExit(0 if run(a.exe.resolve(), a.original.resolve(), a.work.resolve()) else 1)
