#!/usr/bin/env python3
"""Tiny generated fixtures only. No external video or metric tools required."""
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import zlib
import json

from study import ROOT, check, extract, sha


def run(*args, bad=False):
    cmd = [str(p) for p in args]
    p = subprocess.run(cmd, capture_output=True, timeout=60)
    check(p.returncode == int(bad), (cmd, p.returncode, p.stderr.decode(errors="replace")))


def evidence():
    frozen = json.loads((ROOT / "cq1-frozen.json").read_text())
    archive = json.loads((ROOT / "cq1-results.json").read_text())
    check(sha(ROOT / "cq1.cpp") == frozen["cpp_sha256"], "source mismatch")
    check(sha(ROOT / "cq1-frozen.json") == archive["freeze_sha256"], "protocol mismatch")
    rows = archive["results"]
    check([p["input"] for p in rows] == [x[0] for x in frozen["tests"]], "incomplete inputs")
    for p in rows:
        check(0 < p["bytes"] - p["base_bytes"] == p["overhead"], "byte accounting")
        check(100*p["bytes"] <= 101*p["base_bytes"], "overhead")
        for m in ("ssim", "psnr", "vmaf"):
            change = p["after"][m] - p["before"][m]
            check(abs(change-p[m+"_delta"]) < 1e-7 and change >= 0, m)
        for m in ("ssim_y", "psnr_y", "vmaf"):
            check(p["before"][m] == p["after"][m], "luma result changed")
    check(sum(p["ssim_delta"] >= .001 for p in rows) >= 2, "missed SSIM floor")


def test(xcodec, cq1):
    study = (sys.executable, "-B", ROOT / "study.py")
    with tempfile.TemporaryDirectory() as d:
        t = Path(d)
        raw, base, refined, packed, before, capsule, restored, out, broken = (
            t / k for k in ("in", "base", "r", "packed", "before", "capsule", "restored", "screen", "bad"))
        for w, h, n in ((32, 32, 1), (66, 50, 9)):
            frames = b"".join(bytes((x*x//5 + y*3 + u*17 + p*31) & 255
                                    for p in (0, 1, 2)
                                    for y in range(h if p == 0 else h//2)
                                    for x in range(w if p == 0 else w//2)) for u in range(n))
            raw.write_bytes(frames)
            run(xcodec, "encode-super", raw, base, w, h, n, 24)
            run(xcodec, "refine", base, refined, raw)
            run(xcodec, "repack", refined, packed)
            run(xcodec, "decode", packed, before)
            run(*study, "fit", "--xcodec", xcodec, "--cq1", cq1, packed, raw, capsule)
            stream = packed.read_bytes()
            expected = before.read_bytes()
            capsule_bytes = capsule.read_bytes()
            check(extract(capsule) == stream, "base not recovered")
            run(*study, "extract", capsule, capsule, bad=True)
            run(*study, "decode", "--cq1", cq1, capsule, raw, bad=True)
            check(capsule.read_bytes() == capsule_bytes and raw.read_bytes() == frames, "alias")
            for name in (raw, base, refined, packed, before):
                name.unlink()
            run(*study, "decode", "--cq1", cq1, capsule, out)
            run(*study, "extract", capsule, restored)
            check(restored.read_bytes() == stream, "base differs")
            final = out.read_bytes()
            check(len(final) == len(frames), "bad output size")
            for i in range(n):
                off = i*w*h*3//2
                check(final[off:off+w*h] == expected[off:off+w*h], "luma changed")
            for name in (restored, out, capsule):
                name.unlink()
        # Test both the native decoder and the isolated front end.
        def modify(pos, x):
            return capsule_bytes[:pos]+x+capsule_bytes[pos+len(x):]

        def large():
            # Legal dimensions but >80,000,000 bytes decoded. Both CRCs
            # are repaired so the explicit experiment size check is hit.
            b = bytearray(stream)
            b[4:11] = struct.pack("<HH", 3840, 2160)+(104).to_bytes(3, "little")
            struct.pack_into("<I", b, 12, zlib.crc32(b[:12]))
            p = bytearray(capsule_bytes[:-len(stream)])
            struct.pack_into("<I", p, 8, zlib.crc32(b))
            return p+b

        for damaged in (capsule_bytes[:8], capsule_bytes[:-1], capsule_bytes+b"x", large(),
                        modify(0, b"X"), modify(4, b"\xff"*4), modify(12, b"\xff"*4),
                        modify(20, b"\x01"), modify(16, bytes([capsule_bytes[16]^1])),
                        modify(8, bytes([capsule_bytes[8]^1]))):
            broken.write_bytes(damaged)
            run(cq1, "decode", broken, out, bad=True)
            out.unlink(missing_ok=True)
            run(*study, "decode", "--cq1", cq1, broken, out, bad=True)
            check(not out.exists(), "failed input published an output")
    print("CQA1: byte accounting, base recovery, exact luma, standalone replay and corruption checks passed")


if __name__ == "__main__":
    if len(sys.argv) != 3:
        raise SystemExit("usage: python3 test_cq1.py XCODEC CQ1")
    evidence()
    test(*[Path(x).resolve(strict=True) for x in sys.argv[1:]])
