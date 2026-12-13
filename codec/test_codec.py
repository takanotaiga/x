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
    # Large enough to exercise the adaptive interval search, not its
    # small-picture fallback. Include motion and a scene change.
    w, h, n = 158, 110, 8
    count = w*h*3//2
    clip = b"".join(bytes((x + 3*y + (t if t < 5 else 97)) & 255
                          for y in range(h) for x in range(w))
                    + bytes([128+t])*(count-w*h) for t in range(n))
    src.write_bytes(clip)
    run("encode", src, stream, w, h, n, 0)
    base = stream.read_bytes()
    if base[:4] != b"GAL\x04":
        raise AssertionError("missing adaptive profile")
    run("decode", stream, decoded)
    if decoded.read_bytes() != clip:
        raise AssertionError("adaptive exact reconstruction")
    run("encode-mix", src, stream, w, h, n, 0)
    mix = stream.read_bytes()
    if mix[:4] != b"GAL\x07":
        raise AssertionError("missing adaptive entropy profile")
    src.unlink()
    run("decode", stream, decoded)
    if decoded.read_bytes() != clip:
        raise AssertionError("adaptive entropy reconstruction")
    src.write_bytes(clip)
    run("encode-compact", src, stream, w, h, n, 0)
    compact = stream.read_bytes()
    if compact[:4] != b"GAL\x0a" or compact[11] != 0:
        raise AssertionError("missing compact profile")
    src.unlink()
    run("decode", stream, decoded)
    if decoded.read_bytes() != clip:
        raise AssertionError("compact exact reconstruction")
    src.write_bytes(clip)
    run("encode-compact", src, stream, w, h, n, 0)
    if stream.read_bytes() != compact:
        raise AssertionError("nondeterministic compact encode")
    run("encode-compact", src, stream, w, h, n, 1, ok=False)
    run("encode-best", src, stream, w, h, n, 0)
    if stream.stat().st_size > min(len(base), len(mix), len(compact)):
        raise AssertionError("best search regressed size")
    run("decode", stream, decoded)
    if decoded.read_bytes() != clip:
        raise AssertionError("best exact reconstruction")
    run("encode-best", src, stream, w, h, n, 1, ok=False)
    run("encode-mix", src, stream, w, h, n, 1, ok=False)
    alias = folder / "alias.yuv"
    alias.hardlink_to(src)
    run("encode", src, alias, w, h, n, 0, ok=False)
    if src.read_bytes() != clip:
        raise AssertionError("input truncated")
    # GAL6: enumerate all samples, including intermediate references.
    # The small-picture interval schedule guarantees non-anchor frames.
    for w, h, n in ((2, 2, 1), (18, 30, 5), (64, 48, 11), (158, 110, 7)):
        frame = w*h*3//2
        data = bytes(rng.getrandbits(8) for _ in range(frame*n))
        src.write_bytes(data)
        run("encode-mix", src, stream, w, h, n, 0)
        run("decode", stream, decoded)
        if decoded.read_bytes() != data:
            raise AssertionError(("adaptive entropy random round trip", w, h, n))
        run("encode-compact", src, stream, w, h, n, 0)
        src.unlink()
        run("decode", stream, decoded)
        if decoded.read_bytes() != data:
            raise AssertionError(("compact random round trip", w, h, n))
        for bound in (1, 2, 7, 16):
            src.write_bytes(data)
            run("encode-near", src, stream, w, h, n, bound)
            payload = stream.read_bytes()
            if payload[:4] != b"GAL\x06" or payload[11] != bound:
                raise AssertionError("missing bounded-error profile")
            src.unlink()
            run("decode", stream, decoded)
            restored = decoded.read_bytes()
            if (len(restored) != len(data) or restored[:frame] != data[:frame]
                    or restored[-frame:] != data[-frame:]):
                raise AssertionError("bad near-lossless anchor or length")
            peak = max(abs(a-b) for a, b in zip(data, restored))
            if peak > bound or (n > 1 and w*h < 16384 and peak != bound):
                raise AssertionError(("sample bound", w, h, n, bound, peak))
            # Changing the entropy model must preserve GAL6 samples.
            src.write_bytes(data)
            run("encode-near-mix", src, stream, w, h, n, bound)
            if stream.read_bytes()[:4] != b"GAL\x08":
                raise AssertionError("missing bounded-error mixed profile")
            src.unlink()
            run("decode", stream, decoded)
            if decoded.read_bytes() != restored:
                raise AssertionError(("near entropy mismatch", w, h, n, bound))
    src.write_bytes(data)
    for bound in (0, 17, 256):
        run("encode-near-mix", src, stream, w, h, n, bound, ok=False)
        run("encode-near", src, stream, w, h, n, bound, ok=False)
    # GAL9: inferred and explicit motion, split predictions, large and
    # small residual transforms. Include short and non-aligned GOPs.
    for w, h, n, q in ((2, 2, 1, 1), (18, 30, 5, 19), (64, 48, 11, 32),
                       (98, 66, 10, 255), (128, 96, 9, 8)):
        frame = w*h*3//2
        texture = bytes(rng.getrandbits(8) for _ in range(frame))
        data = b"".join(texture[t:] + texture[:t] for t in range(n))
        src.write_bytes(data)
        run("encode-rd", src, stream, w, h, n, q)
        first = stream.read_bytes()
        if first[:4] != b"GAL\x09" or first[11] != q:
            raise AssertionError("missing multiscale partition profile")
        src.unlink()
        run("decode", stream, decoded)
        if decoded.stat().st_size != len(data):
            raise AssertionError("partitioned output size")
        src.write_bytes(data)
        run("encode-rd", src, stream, w, h, n, q)
        if stream.read_bytes() != first:
            raise AssertionError("nondeterministic partitioned encode")
    for invalid_q in (0, 256):
        run("encode-rd", src, stream, w, h, n, invalid_q, ok=False)
    # GAL11: compare unpartitioned and split 32x32 regions, including
    # incomplete edges and highly structured moving texture.
    for w, h, n, q in ((2, 2, 1, 1), (32, 32, 2, 255), (34, 18, 3, 16),
                       (98, 66, 10, 24), (128, 96, 9, 8)):
        frame = w*h*3//2
        data = b"".join(
            bytes(((x+t)**2 // 11 + 2*y + 11*t) & 255
                  for y in range(h) for x in range(w))
            + bytes([125+t]) * (frame-w*h) for t in range(n))
        src.write_bytes(data)
        run("encode-super", src, stream, w, h, n, q)
        first = stream.read_bytes()
        if first[:4] != b"GAL\x0b" or first[11] != q:
            raise AssertionError("missing large-region profile")
        src.unlink()
        run("decode", stream, decoded)
        result = decoded.read_bytes()
        if len(result) != len(data):
            raise AssertionError("large-region output size")
        if q <= 24 and sum((a-b)**2 for a, b in zip(result, data)) > len(data)*400:
            raise AssertionError("large-region reconstruction error")
        src.write_bytes(data)
        run("encode-super", src, stream, w, h, n, q)
        if stream.read_bytes() != first:
            raise AssertionError("nondeterministic large-region encode")
    for invalid_q in (0, 256):
        run("encode-super", src, stream, w, h, n, invalid_q, ok=False)
    print("Gale tests passed: lossless, best search, repeatability, padding, bad streams.")


def test_refine(executable, folder):
    src = folder / "raw.yuv"
    base = folder / "base.x"
    refined = folder / "window.x"
    decoded = folder / "result.yuv"

    def run(*args, ok=True):
        result = subprocess.run([executable, *map(str, args)], capture_output=True)
        if result.returncode != (0 if ok else 1):
            raise AssertionError((args, result.returncode, result.stderr.decode(errors="replace")))

    # Include fewer frames than the two-sided window and both partial
    # and complete GOPs. No decoder call needs the raw input or the base.
    for w, h, n in ((2, 2, 1), (18, 30, 2), (32, 32, 4), (98, 66, 6), (174, 114, 10)):
        frame = w*h*3//2
        original = b"".join(
            bytes(((x+t)**2 // 19 + (y-t)**2 // 5 + 9*((x+t) % 5)) & 255
                  for y in range(h) for x in range(w))
            + bytes([123+t]) * (frame-w*h) for t in range(n))
        src.write_bytes(original)
        run("encode-super", src, base, w, h, n, 24)
        data = base.read_bytes()
        run("refine", base, refined, src)
        packet = refined.read_bytes()
        if packet[:4] != b"GAL\x0c" or packet[4:12] != data[4:12]:
            raise AssertionError("bad temporal profile header")
        if len(packet) < len(data) + 13*n:
            raise AssertionError("missing in-band filter packets")
        base.unlink()
        src.unlink()
        run("decode", refined, decoded)
        result = decoded.read_bytes()
        if len(result) != len(original):
            raise AssertionError("wrong display frame count")
        base.write_bytes(data)
        run("decode", base, decoded)
        previous = decoded.read_bytes()
        for t in range(n):
            c = slice(t*frame+w*h, (t+1)*frame)
            if result[c] != previous[c]:
                raise AssertionError("display refinement changed chroma")
        src.write_bytes(original)
        run("refine", base, refined, src)
        if refined.read_bytes() != packet:
            raise AssertionError("nondeterministic refinement")

    # Last packet is always a display filter. Cover checksum failure,
    # truncation and trailing bytes, and both forms of input aliasing.
    run("refine", base, base, src, ok=False)
    run("refine", base, src, src, ok=False)
    if src.read_bytes() != original or base.read_bytes() != data:
        raise AssertionError("refinement overwrote an input")
    run("refine", refined, folder / "recursive.x", src, ok=False)
    for bad in (packet[:-1], packet[:-1]+bytes([packet[-1]^1]), packet+b"\0"):
        refined.write_bytes(bad)
        run("decode", refined, decoded, ok=False)
    src.write_bytes(original[:-1])
    run("refine", base, refined, src, ok=False)
    src.write_bytes(original)
    base.write_bytes(data[:-1]+bytes([data[-1]^1]))
    run("refine", base, refined, src, ok=False)
    print("Gale temporal refinement: alignment, ordering, CRC and aliases passed.")


if __name__ == "__main__":
    if len(sys.argv) != 2:
        raise SystemExit("usage: python3 test_codec.py ./xcodec")
    with tempfile.TemporaryDirectory() as tmp:
        test(Path(sys.argv[1]).resolve(), Path(tmp))
        test_refine(Path(sys.argv[1]).resolve(), Path(tmp))
