#!/usr/bin/env python3
"""Synthetic roundtrip, deterministic bitstream and truncation rejection."""
import pathlib
import random
import subprocess
import sys
import tempfile


def main():
    exe = pathlib.Path(sys.argv[1]).resolve()
    w, h, frames = 64, 48, 9
    count = w * h * 3 // 2 * frames
    pattern = b"".join(
        bytes((21 * x + 11 * y + 7 * t + (37 if 8 <= x - t < 20 else 0)) % 256
              for y in range(h) for x in range(w)) +
        bytes((z + t) % 256 for z in range(w * h // 2))
        for t in range(frames)
    )
    with tempfile.TemporaryDirectory() as box:
        p = pathlib.Path(box)
        raw, stream, stream2, decoded = (p / f for f in ("input.yuv", "test.x", "repeat.x", "out.yuv"))
        for source, exact in ((bytes(count), True), (pattern, False)):
            raw.write_bytes(source)
            for target in (stream, stream2):
                subprocess.run([exe, "encode", raw, target, str(w), str(h), str(frames), "8"], check=True)
            assert stream.read_bytes() == stream2.read_bytes(), "non-deterministic encode"
            subprocess.run([exe, "decode", stream, decoded], check=True)
            samples = decoded.read_bytes()
            assert len(samples) == count, "incorrect number of decoded samples"
            if exact:
                assert samples == source, "flat black was not reproduced exactly"
            else:
                mse = sum((a - b) ** 2 for a, b in zip(source, samples)) / count
                assert mse < 144, f"unexpected smoke-test distortion: {mse}"
        noise = random.Random(937).randbytes(count)
        raw.write_bytes(noise)
        lossless = p / "lossless.x"
        subprocess.run([exe, "encode", raw, lossless, str(w), str(h), str(frames), "0"], check=True)
        subprocess.run([exe, "decode", lossless, decoded], check=True)
        assert decoded.read_bytes() == noise, "lossless profile changed samples"
        truncated = p / "truncated.x"
        truncated.write_bytes(stream.read_bytes()[:-5])
        check = subprocess.run([exe, "decode", truncated, decoded], capture_output=True)
        assert check.returncode > 0, "truncated stream was not cleanly rejected"
    print("codec smoke checks passed")


if __name__ == "__main__":
    main()
