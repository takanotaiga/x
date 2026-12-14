#!/usr/bin/env python3
"""Functional checks only; no source from the measurement families."""
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory

binary_dir = Path(sys.argv[1]).resolve()
with TemporaryDirectory() as wd:
    src, stream, out = (Path(wd) / x for x in ("input.yuv", "stream.x", "out.yuv"))

    def run(binary, *args, ok=True):
        result = subprocess.run([binary_dir / binary, *map(str, args)], cwd=wd, capture_output=True)
        if result.returncode != (0 if ok else 1):
            raise RuntimeError((binary, args, result.stderr.decode()))

    for w, h, frames in [(2, 2, 1), (34, 18, 5), (94, 66, 3)]:
        size = w*h*frames*3//2
        for seq in (bytes(size), b"\xff"*size, bytes(i % 256 for i in range(size))):
            for cmd in ("encode-ring", "encode-ring-safe"):
                src.write_bytes(seq)
                run("ring", cmd, src, stream, w, h, frames, 1, ok=False)
                run("ring", cmd, src, stream, w, h, frames, 0)
                src.unlink()
                run("portable", "decode", stream, out)
                if out.read_bytes() != seq:
                    raise RuntimeError("mismatch")
                encoded = stream.read_bytes()
                if cmd == "encode-ring":
                    run("original", "decode", stream, out, ok=False)
                for bad in (encoded[:11], encoded[:-1], encoded+b"\x00",
                            encoded[:-1]+bytes([encoded[-1]^1])):
                    stream.write_bytes(bad)
                    run("ring", "decode", stream, out, ok=False)
