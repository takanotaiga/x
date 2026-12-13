#!/usr/bin/env python3
"""Safe front end for the frozen CQA1 capped research prototype."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile
import zlib

ROOT = Path(__file__).resolve().parent
LIMIT = 80_000_000


def sha(path):
    h = hashlib.sha256()
    with Path(path).open("rb") as f:
        for data in iter(lambda: f.read(1 << 20), b""):
            h.update(data)
    return h.hexdigest()


def check(ok, why):
    if not ok:
        raise ValueError(why)


def inspect_base(data):
    check(16 <= len(data) <= 100_000_000 and data[:4] == b"GAL\x0e", "expected GAL14")
    check(zlib.crc32(data[:12]) == int.from_bytes(data[12:16], "little"), "header CRC")
    w, h = struct.unpack_from("<HH", data, 4)
    n = int.from_bytes(data[8:11], "little")
    check(32 <= w <= 8192 and 32 <= h <= 8192 and w*h <= 36_000_000
          and not (w | h) & 1 and 0 < n <= 1_000_000 and data[11], "invalid format")
    check(w*h*3//2*n <= LIMIT, "decoded sequence exceeds the 80,000,000-byte lab cap")
    off = 16
    for _ in range(2*n):
        check(off+8 <= len(data), "short packet header")
        length, crc = struct.unpack_from("<II", data, off)
        off += 8
        check(5 <= length <= 12*w*h+32768 and off+length <= len(data), "bad packet size")
        check(data[off] == 0 and zlib.crc32(data[off:off+length]) == crc, "bad packet CRC")
        off += length
    check(off == len(data), "trailing data")
    return w, h, n


def extract(path):
    """Extract framed GAL14 bytes; this does not evaluate correction semantics."""
    check(25 <= path.stat().st_size <= 100_000_000, "capsule length")
    raw = path.read_bytes()
    magic, size, crc, weights, wcrc = struct.unpack_from("<4sIIII", raw)
    check(magic == b"CQA\x01" and weights+size+20 == len(raw), "capsule header")
    check(5 <= weights <= 16384 and raw[20] == 0, "weight length or range prefix")
    check(zlib.crc32(raw[20:20+weights]) == wcrc, "weight CRC")
    base = raw[20+weights:]
    check(zlib.crc32(base) == crc, "base CRC")
    inspect_base(base)
    return base


def limit():
    import resource
    cap = 768 << 20
    soft, hard = resource.getrlimit(resource.RLIMIT_AS)
    for bound in (soft, hard):
        if bound != resource.RLIM_INFINITY:
            cap = min(cap, bound)
    resource.setrlimit(resource.RLIMIT_AS, (cap, cap))


def run(*args):
    cap = limit if sys.platform.startswith("linux") else None
    subprocess.run(list(map(str, args)), check=True, preexec_fn=cap)


def fit(xcodec, cq1, base, raw, out, tmp):
    check(base.stat().st_size <= 100_000_000, "oversized base")
    data = base.read_bytes()
    w, h, n = inspect_base(data)
    check(raw.stat().st_size == w*h*3//2*n, "wrong I420 length")
    decoded = tmp / "base.yuv"
    run(xcodec, "decode", base, decoded)
    run(cq1, "fit", base, decoded, raw, out)
    check(extract(out) == data, "embedded stream changed")
    return decoded


def verify(args, tmp):
    import importlib.util
    spec = importlib.util.spec_from_file_location("rd", args.bench / "rd.py")
    sys.path.insert(0, str(args.bench))
    rd = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(rd)
    protocol = json.loads((ROOT / "cq1-frozen.json").read_text())
    archive = json.loads((ROOT / "cq1-results.json").read_text())
    check(sha(ROOT / "cq1-frozen.json") == archive["freeze_sha256"], "freeze changed")
    check(sha(ROOT / "cq1.cpp") == protocol["cpp_sha256"], "model changed")
    check(sha(args.vmaf) == protocol["vmaf_sha256"], "VMAF build changed")
    row, = (p for p in archive["results"] if p["input"] == args.tag)
    test, = (t for t in protocol["tests"] if t[0] == args.tag)
    _, w, h, n, fps, _, _, base_sha, before_sha = test
    check(sha(args.base) == base_sha and sha(args.raw) == row["source_sha256"], "input hash")
    packet = tmp / "candidate.cqa"
    decoded = fit(args.xcodec, args.cq1, args.base, args.raw, packet, tmp)
    check(sha(decoded) == before_sha, "base reconstruction changed")
    check(sha(packet) == row["encoded_sha256"], "capsule changed")
    shown = tmp / "candidate.yuv"
    run(args.cq1, "decode", packet, shown)
    check(sha(shown) == row["decoded_sha256"], "standalone reconstruction changed")
    with decoded.open("rb") as a, shown.open("rb") as b:
        for _ in range(n):
            check(a.read(w*h) == b.read(w*h), "changed luma")
            a.seek(w*h//2, 1)
            b.seek(w*h//2, 1)
    meta = dict(width=w, height=h, frames=n, fps=fps)
    for key, path in (("before", decoded), ("after", shown)):
        scores = rd.quality(meta, args.raw, path, args.vmaf, protocol["vmaf_model"], single_thread=True)
        check(all(abs(scores[k]-value) <= 1e-6 for k, value in row[key].items()), f"{key} metrics")
    print(json.dumps(row, indent=2))


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    modes = cli.add_subparsers(dest="mode", required=True)
    for key in ("fit", "decode", "extract", "verify"):
        p = modes.add_parser(key)
        if key in ("fit", "verify"):
            p.add_argument("--xcodec", type=Path, required=True)
            p.add_argument("base", type=Path)
            p.add_argument("raw", type=Path)
        else:
            p.add_argument("capsule", type=Path)
        if key != "extract":
            p.add_argument("--cq1", type=Path, required=True)
        if key == "verify":
            p.add_argument("--bench", type=Path, required=True, help="directory containing rd.py")
            p.add_argument("--vmaf", type=Path, required=True)
            p.add_argument("--tag", choices=["strip", "FourPeople", "BlueSky"], required=True)
        else:
            p.add_argument("output", type=Path)
    args = cli.parse_args()
    for key, value in vars(args).items():
        if isinstance(value, Path) and key != "output":
            setattr(args, key, value.resolve(strict=True))
    with tempfile.TemporaryDirectory() as d:
        tmp = Path(d)
        if args.mode == "verify":
            return verify(args, tmp)
        check(not args.output.exists() and not args.output.is_symlink(), "output must be new")
        result = tmp / "out"
        if args.mode == "fit":
            fit(args.xcodec, args.cq1, args.base, args.raw, result, tmp)
        elif args.mode == "decode":
            extract(args.capsule)
            run(args.cq1, "decode", args.capsule, result)
        else:
            result.write_bytes(extract(args.capsule))
        with result.open("rb") as src, args.output.open("xb") as dst:
            shutil.copyfileobj(src, dst)


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        raise SystemExit(str(error))
