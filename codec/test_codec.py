#!/usr/bin/env python3
"""End-to-end CLI tests; fixture data generated locally, standard library only."""
import hashlib
from pathlib import Path
import random
import subprocess
import sys
import tempfile


def test(executable, folder):
    src = folder / "input.yuv"
    stream = folder / "encoded.x"
    decoded = folder / "decoded.yuv"

    def run(*args, ok=True):
        result = subprocess.run([executable, *map(str, args)], capture_output=True)
        if result.returncode != (0 if ok else 1):
            raise AssertionError((args, result.returncode, result.stderr.decode(errors="replace")))

    rng = random.Random(901329)
    for w, h, n in ((2, 2, 1), (10, 6, 2), (18, 30, 4), (64, 48, 9), (98, 66, 11)):
        count = w * h * 3 // 2 * n
        data = bytes(rng.getrandbits(8) for _ in range(count))
        for q in (0, 1, 19, 255):
            src.write_bytes(data)
            run("encode", src, stream, w, h, n, q)
            src.unlink()  # decoder has no access to the original
            run("decode", stream, decoded)
            restored = decoded.read_bytes()
            if len(restored) != count or (q == 0 and restored != data):
                raise AssertionError(("reconstruction", w, h, n, q))
            expected = hashlib.sha256(stream.read_bytes()).digest()
            src.write_bytes(data)
            run("encode", src, stream, w, h, n, q)
            if expected != hashlib.sha256(stream.read_bytes()).digest():
                raise AssertionError(("nondeterministic same-binary encode", w, h, n, q))

    size = 64 * 48 * 3 // 2 * 10
    for value in (0, 128, 255):
        src.write_bytes(bytes([value]) * size)
        run("encode", src, stream, 64, 48, 10, 0)
        run("decode", stream, decoded)
        if decoded.read_bytes() != src.read_bytes():
            raise AssertionError(("constant", value))
    data = stream.read_bytes()
    for bad in (b"", data[:11], data[:-1], data+b"\0",
                bytes([data[0]^1])+data[1:], data[:-1]+bytes([data[-1]^1])):
        stream.write_bytes(bad)
        run("decode", stream, decoded, ok=False)
    for invalid in ((63, 48, 1, 0), (64, 48, 0, 1), (64, 48, 1, 256), (64, 48, 11, 0)):
        run("encode", src, stream, *invalid, ok=False)
    print("Gale smoke tests passed: lossless, repeatability, edge padding, bad streams.")


if __name__ == "__main__":
    if len(sys.argv) != 2:
        raise SystemExit("usage: python3 test_codec.py ./xcodec")
    with tempfile.TemporaryDirectory() as tmp:
        test(Path(sys.argv[1]).resolve(), Path(tmp))

