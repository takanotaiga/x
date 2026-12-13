#!/usr/bin/env python3
"""Independently decode GAL6/GAL8 and check every 8-bit I420 sample against its bound."""
import argparse
import hashlib
import json
import math
from pathlib import Path
import subprocess
import tempfile


def sha(path):
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def read_header(stream):
    # The decoder checks the header CRC. Independently bind the report to
    # the encoded geometry, frame count and advertised maximum error.
    with stream.open("rb") as f:
        header = f.read(16)
    if len(header) != 16 or header[:3] != b"GAL":
        raise ValueError("invalid GAL header")
    w, h, n = (int.from_bytes(header[i:j], "little") for i, j in ((4, 6), (6, 8), (8, 11)))
    return header[3], w, h, n, header[11]


def dimensions(stream):
    version, w, h, n, bound = read_header(stream)
    if version not in (6, 8) or not 1 <= bound <= 16:
        raise ValueError("expected GAL6 or GAL8 bounded-error bitstream")
    return w, h, n, bound


def stats(sse, samples, peak):
    score = 10 * math.log10(255**2 * samples / sse) if sse else "lossless"
    return {"samples": samples, "sse": sse, "peak": peak, "PSNR": score}


def audit(raw, decoded, w, h, n, bound):
    if min(w, h, n) < 1 or w % 2 or h % 2 or not 1 <= bound <= 16:
        raise ValueError("invalid I420 geometry, length or bound")
    frame_bytes = w * h * 3 // 2
    if not raw.stat().st_size == decoded.stat().st_size == frame_bytes * n:
        raise ValueError("wrong I420 reference/decode size or frame count")
    frames = []
    with raw.open("rb") as r, decoded.open("rb") as d:
        for frame in range(n):
            planes = {}
            for name, size in zip("YUV", (w * h, w * h // 4, w * h // 4)):
                # Counts give the exact integer SSE and maximum error. No
                # external packages, colorspace conversion or frame sampling.
                freq = [0] * 256
                for a, b in zip(r.read(size), d.read(size)):
                    freq[abs(a - b)] += 1
                if sum(freq) != size:
                    raise ValueError("short I420 plane")
                peak = max(k for k, count in enumerate(freq) if count)
                if peak > bound:
                    raise ValueError(f"bound {bound} exceeded in frame {frame} {name}: {peak}")
                planes[name] = stats(sum(k * k * count for k, count in enumerate(freq)), size, peak)
            total = stats(sum(p["sse"] for p in planes.values()), frame_bytes,
                          max(p["peak"] for p in planes.values()))
            frames.append({"frame": frame, "planes": planes, **total})
    return {"bound": bound, "frames": frames,
            **stats(sum(f["sse"] for f in frames), frame_bytes * n, max(f["peak"] for f in frames))}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("codec", "reference", "stream"):
        parser.add_argument(name, type=Path)
    args = parser.parse_args()
    geometry = dimensions(args.stream)
    with tempfile.TemporaryDirectory() as tmp:
        decoded = Path(tmp) / "decoded.yuv"
        subprocess.run([args.codec.resolve(), "decode", args.stream, decoded], check=True)
        record = audit(args.reference, decoded, *geometry)
        record.update(decoded_sha256=sha(decoded), stream_sha256=sha(args.stream),
                      reference_sha256=sha(args.reference), bytes=args.stream.stat().st_size)
        print(json.dumps(record, indent=2, allow_nan=False))


if __name__ == "__main__":
    main()
