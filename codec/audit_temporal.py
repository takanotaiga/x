#!/usr/bin/env python3
"""Audit GAL11→12 picture identity or GAL12→14 filter identity and framing."""
from pathlib import Path
import hashlib
import json
import struct
import sys
import zlib


def audit(base_path, refined_path, *, repack=False):
    def read_checked(file, version):
        header = file.read(16)
        if (len(header) != 16 or header[:4] != b"GAL"+bytes([version])
                or int.from_bytes(header[12:], "little") != zlib.crc32(header[:12])):
            raise ValueError(f"invalid GAL{version} header")
        return header

    def packet(file, limit):
        prefix = file.read(8)
        if len(prefix) != 8:
            raise ValueError("short packet header")
        length, crc = struct.unpack("<II", prefix)
        if not 5 <= length <= limit:
            raise ValueError("packet size out of range")
        data = file.read(length)
        if (len(data) != length or data[0] or zlib.crc32(data) != crc):
            raise ValueError("short, corrupt or invalid arithmetic packet")
        return prefix + data

    with base_path.open("rb") as base, refined_path.open("rb") as refined:
        header = read_checked(base, 12 if repack else 11)
        if header[4:12] != read_checked(refined, 14 if repack else 12)[4:12]:
            raise ValueError("dimension, frame count or Q mismatch")
        w, h = struct.unpack_from("<HH", header, 4)
        n = int.from_bytes(header[8:11], "little")
        if (not 1 <= n <= 1_000_000 or not header[11] or not 0 < w <= 8192
                or not 0 < h <= 8192 or w*h > 36_000_000 or (w|h) & 1):
            raise ValueError("invalid stream geometry")
        total, rewritten, shown, pictures = 0, 0, 0, 0
        sizes = []
        digest = hashlib.sha256()

        def picture():
            nonlocal total, rewritten, pictures
            limit = 12*w*h+32768
            data = packet(base, limit)
            dst = packet(refined, limit)
            rewritten += len(dst)
            if not repack and dst != data:
                raise ValueError(f"picture packet {pictures} differs")
            total += len(data)
            pictures += 1

        def display_filter():
            data = packet(refined, 8192)
            if repack and packet(base, 8192) != data:
                raise ValueError(f"filter packet {len(sizes)} differs")
            sizes.append(len(data))
            digest.update(data)

        def show():
            nonlocal shown
            if shown >= 2:
                display_filter()
            shown += 1

        def interpolate(a, b):
            if b-a < 2:
                return
            m = (a+b)//2
            picture()
            interpolate(a, m)
            show()
            interpolate(m, b)

        picture()
        show()
        for a in range(0, n-1, 8):
            b = min(n-1, a+8)
            picture()
            interpolate(a, b)
            show()
        for _ in range(min(2, n)):
            display_filter()
        if pictures != n or shown != n or len(sizes) != n or base.read(1) or refined.read(1):
            raise ValueError("wrong packet count or trailing bytes")
        if repack:
            # Both files include the temporal payload. This checks packet
            # identity only; use unpack + cmp for picture syntax equality.
            return {"header_bytes": 16, "picture_packets": n,
                    "original_framed_picture_bytes": total, "packed_framed_picture_bytes": rewritten,
                    "identical_framed_filter_bytes": sum(sizes), "identical_filter_packets": len(sizes),
                    "filter_packets_sha256": digest.hexdigest()}
        return {"identical_picture_packets": n, "filter_packets": len(sizes),
                "base_bytes": total+16, "refined_bytes": total+16+sum(sizes),
                "filter_bytes": sum(sizes), "min_filter_bytes": min(sizes),
                "max_filter_bytes": max(sizes), "filter_packets_sha256": digest.hexdigest()}


if __name__ == "__main__":
    repack = sys.argv[1:2] == ["--repack"]
    inputs = sys.argv[2:] if repack else sys.argv[1:]
    if len(inputs) != 2:
        raise SystemExit("usage: python3 audit_temporal.py BASE.x REFINED.x\n"
                         "       python3 audit_temporal.py --repack REFINED.x PACKED.x")
    print(json.dumps(audit(*map(Path, inputs), repack=repack), indent=2))
