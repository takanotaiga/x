#!/usr/bin/env python3
"""Strict optional replay on an existing capsule and its matching I420 source."""
import argparse
import hashlib
from pathlib import Path
import sys
import tempfile

from check import FREEZE, HERE, LAB, check, read


def packet_totals(base):
    """GAL14 fixed 8-picture hierarchy, with two-picture-delayed filter packets.

    The caller must validate header, dimensions, frame count and every CRC first.
    """
    length = int.from_bytes(base[8:11], "little")
    at, shown = 16, 0
    totals = dict(intra=0, anchor=0, bidirectional=0, filter=0)

    def packet(kind):
        nonlocal at
        size = 8 + int.from_bytes(base[at:at+4], "little")
        totals[kind] += size
        at += size

    def show():
        nonlocal shown
        if shown >= 2:
            packet("filter")
        shown += 1

    def interior(a, b):
        if b-a > 1:
            m = (a+b)//2
            packet("bidirectional")
            interior(a, m)
            show()
            interior(m, b)

    packet("intra")
    show()
    for a in range(0, length-1, 8):
        b = min(a+8, length-1)
        packet("anchor")
        interior(a, b)
        show()
    for _ in range(min(length, 2)):
        packet("filter")
    check(shown == length and at == len(base), "inconsistent packet schedule")
    return totals


def verify(args, temp):
    sys.path[:0] = [str(LAB), str(args.bench.resolve(strict=True))]
    import study
    import rd
    protocol = read(HERE / "protocol.json", FREEZE)
    frozen = read(LAB / "cq1-frozen.json", protocol["q24_freeze_sha256"])
    old = read(LAB / "cq1-results.json", protocol["q24_results_sha256"])
    new = read(HERE / "observations.json")
    check(new["protocol_sha256"] == FREEZE, "changed protocol")
    check(study.sha(args.vmaf) == frozen["vmaf_sha256"], "different VMAF build")
    spec, = (x for x in frozen["tests"] if x[0] == args.tag)
    _, w, h, n, fps, _, _, base_hash, decoded_hash = spec
    if args.q == 24:
        point, = (r for r in old["results"] if r["input"] == args.tag)
    else:
        point, = (r for r in new["results"] if (r["input"], r["q"]) == (args.tag, args.q))
        base_hash, decoded_hash = point["base_sha256"], point["base_decoded_sha256"]
    check(study.sha(args.raw) == point["source_sha256"], "wrong I420")
    check(args.capsule.stat().st_size == point["bytes"] and
          study.sha(args.capsule) == point["encoded_sha256"], "wrong capsule")
    base = study.extract(args.capsule)
    check(len(base) == point["base_bytes"] and hashlib.sha256(base).hexdigest() == base_hash,
          "wrong embedded GAL14")
    check(study.inspect_base(base) == (w, h, n) and base[11] == args.q, "header")
    split = packet_totals(base)
    check(split == new["packet_bytes"][args.tag][str(args.q)], "packet accounting")
    packed, before, after = [temp / name for name in ("embedded.x", "before.yuv", "after.yuv")]
    packed.write_bytes(base)
    study.run(args.xcodec, "decode", packed, before)
    study.run(args.cq1, "decode", args.capsule, after)
    check(study.sha(before) == decoded_hash and study.sha(after) == point["decoded_sha256"],
          "raw display mismatch")
    luma = hashlib.sha256()
    with before.open("rb") as a, after.open("rb") as b:
        for _ in range(n):
            y = a.read(w*h)
            check(len(y) == w*h and y == b.read(w*h), "changed luma")
            luma.update(y)
            a.seek(w*h//2, 1)
            b.seek(w*h//2, 1)
    if args.q != 24:
        check(luma.hexdigest() == point["luma_sha256"], "luma digest")
    meta = dict(width=w, height=h, frames=n, fps=fps)
    for name, path in (("before", before), ("after", after)):
        result = rd.quality(meta, args.raw, path, args.vmaf, frozen["vmaf_model"], single_thread=True)
        check(all(abs(result[k]-x) <= 1e-6 for k, x in point[name].items()), name + " metrics")
    print(args.tag, args.q, "bytes, embedded packets, luma, standalone decodes and scores verified")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("tag", choices=["strip", "FourPeople", "BlueSky"])
    parser.add_argument("q", type=int, choices=[20, 24, 28])
    parser.add_argument("raw", type=Path)
    parser.add_argument("capsule", type=Path)
    for opt in ["xcodec", "cq1", "bench", "vmaf"]:
        parser.add_argument("--" + opt, type=Path, required=True)
    args = parser.parse_args()
    for key, value in vars(args).items():
        if isinstance(value, Path):
            setattr(args, key, value.resolve(strict=True))
    with tempfile.TemporaryDirectory() as temp:
        verify(args, Path(temp))


if __name__ == "__main__":
    main()

