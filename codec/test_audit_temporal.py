#!/usr/bin/env python3
"""Tiny synthetic packet tests for the separate GAL12 accounting audit."""
import importlib.util
from pathlib import Path
import struct
import tempfile
import zlib


def test():
    spec = importlib.util.spec_from_file_location("audit", Path(__file__).with_name("audit_temporal.py"))
    audit = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(audit)

    def packet(i):
        data = bytes([0, i, i, i, i])
        return struct.pack("<II", len(data), zlib.crc32(data)) + data

    def header(n, version):
        h = b"GAL"+bytes([version, 16, 0, 16, 0, n, 0, 0, 24])
        return h+struct.pack("<I", zlib.crc32(h))

    def expect_error(repack=False):
        try:
            audit.audit(a, b, repack=repack)
        except ValueError:
            return
        raise AssertionError("invalid packet layout accepted")

    with tempfile.TemporaryDirectory() as folder:
        a, b = Path(folder)/"base", Path(folder)/"refined"
        for n, sequence in [(1, [0, 10]), (2, [0, 1, 10, 11]),
                            (3, [0, 1, 2, 10, 11, 12]),
                            (5, [0, 1, 2, 3, 10, 4, 11, 12, 13, 14])]:
            a.write_bytes(header(n, 11)+b"".join(map(packet, range(n))))
            data = header(n, 12)+b"".join(map(packet, sequence))
            b.write_bytes(data)
            result = audit.audit(a, b)
            assert result["identical_picture_packets"] == n
            assert result["filter_bytes"] == 13*n
            assert result["refined_bytes"] == len(data)
            for invalid in [data[:-1], data+b"x", data[:-1]+bytes([data[-1]^1]),
                            data[:16]+packet(255)+data[29:],
                            header(n+1, 12)+data[16:]]:
                b.write_bytes(invalid)
                expect_error()
            a.write_bytes(data)
            packed = header(n, 14) + b"".join(packet(i+30 if i < 10 else i) for i in sequence)
            b.write_bytes(packed)
            result = audit.audit(a, b, repack=True)
            assert result["identical_filter_packets"] == n
            assert result["identical_framed_filter_bytes"] == 13*n
            assert result["packed_framed_picture_bytes"] == 13*n
            for invalid in [packed[:-1], packed+b"x", packed[:-13]+packet(255),
                            header(n+1, 14)+packed[16:], header(n, 13)+packed[16:]]:
                b.write_bytes(invalid)
                expect_error(repack=True)
            a.write_bytes(header(n, 11)+b"".join(map(packet, range(n))))
        # Valid checksums alone are insufficient: reordering one filter
        # before the expected picture must also fail.
        b.write_bytes(header(5, 12)+b"".join(map(packet, [0, 1, 2, 3, 4, 10, 11, 12, 13, 14])))
        expect_error()
    print("Temporal packet audit fixtures passed")


if __name__ == "__main__":
    test()
