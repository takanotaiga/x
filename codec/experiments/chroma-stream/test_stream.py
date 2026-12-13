#!/usr/bin/env python3
"""Numerical evidence checks and optional generated CLI fixtures; no video download."""
from pathlib import Path
import hashlib
import json
import math
import struct
import subprocess
import sys
import tempfile
import zlib

HERE = Path(__file__).resolve().parent
LAB = HERE.parent / "chroma"


def check(condition, label):
    if not condition:
        raise AssertionError(label)


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def read(name):
    return json.loads((HERE / name).read_text())


def match(point, controls, metric):
    curve = sorted((p[metric], p["bytes"]) for p in controls)
    check(all(a[0] < b[0] and a[1] < b[1] for a, b in zip(curve, curve[1:])),
          "expected strictly monotone measured controls")
    x = point[metric]
    entry = dict(target=x, measured_range=[curve[0][0], curve[-1][0]])
    if x < curve[0][0] or x > curve[-1][0]:
        return dict(entry, status="unbracketed")
    exact = next((b for y, b in curve if x == y), None)
    if exact is None:
        for (a, lo), (b, hi) in zip(curve, curve[1:]):
            if a < x < b:
                size = math.exp(math.log(lo) + (x-a)/(b-a)*math.log(hi/lo))
    else:
        size = exact
    return dict(entry, status="measured" if exact else "interpolated",
                control_bytes=size, x_rate_delta_pct=100*(point["bytes"]/size-1))


def evidence():
    frozen = read("native-cqa-freeze.json")
    check(sha(HERE / "native-cqa-freeze.json") ==
          "465604b96f710f9a9be3f4009686ded5447219d3a37fd3f4ee01a78dc1bb95a8",
          "native protocol has changed")
    check(sha(HERE / "cq-window.cpp") == frozen["sha256_cpp"], "streaming source")
    check(sha(HERE / "windowed.json") == frozen["small_equivalence_sha256"], "pilot manifest")
    check(sha(LAB / "cq1-frozen.json") == frozen["sha256_frozen_lab"], "model protocol")
    check(sha(LAB / "cq1-results.json") == frozen["sha256_frozen_results"], "model evidence")
    pilot = read("windowed.json")
    lab = json.loads((LAB / "cq1-frozen.json").read_text())
    expected = json.loads((LAB / "cq1-results.json").read_text())
    check(pilot["binary_sha256"] == frozen["sha256_binary"], "binary changed")
    check(pilot["cpp_sha256"] == frozen["sha256_cpp"], "wrong pilot source")
    check(len(pilot["trials"]) == len(lab["tests"]) == len(expected["results"]) == 3,
          "missing equivalence test")
    for a, b, c in zip(pilot["trials"], lab["tests"], expected["results"]):
        check(a["case"] == b[0] == c["input"], "trial identity")
        check(a["extracted_base_sha256"] == b[7], "embedded base")
        check(a["capsule_sha256"] == c["encoded_sha256"], "coded bytes")
        check(a["decoded_sha256"] == c["decoded_sha256"], "standalone result")
    doc = read("native-cqa.json")
    check(doc["protocol_sha256"] == sha(HERE / "native-cqa-freeze.json")
          and doc["objective"] == frozen, "protocol mismatch")
    x = doc["candidate"]
    b = doc["base"]
    check(doc["source"]["raw_sha256"] == frozen["source_sha256"], "source digest")
    check(b["bytes"] == frozen["reference_bytes"], "base size")
    check(x["recovered_sha256"] == b["encoded_sha256"] == frozen["reference_stream_sha256"],
          "recovered stream")
    check(b["decoded_sha256"] == frozen["reference_decoded_sha256"], "base reconstruction")
    check(x["bytes"] == x["overhead"] + b["bytes"] and
          x["overhead"] == x["framed_weights_bytes"] + x["header_bytes"] and
          x["header_bytes"] == 12 and 13 <= x["framed_weights_bytes"] <= 16392, "byte count")
    check(x["identical_y_frames"] == doc["source"]["frames"] == 104, "luma length")
    for k in ("psnr_y", "ssim_y", "vmaf"):
        check(x[k] == b[k], f"changed {k}")
    for stage in ("fit", "extract", "standalone"):
        check(x[stage]["wall_s"] >= 0 and
              0 < x[stage]["peak_rss_KiB"] <= 1024*frozen["max_virtual_MiB"], stage)
    check({c: sorted(v["q"] for v in points) for c, points in doc["comparators"].items()} ==
          {"aom": [34, 44], "hevc": [28, 30]}, "changed primary controls")
    metrics = ("psnr", "ssim", "vmaf")

    def dominates(lhs, rhs):
        return (lhs["bytes"] <= rhs["bytes"] and all(lhs[k] >= rhs[k] for k in metrics)
                and (lhs["bytes"] < rhs["bytes"] or any(lhs[k] > rhs[k] for k in metrics)))

    for c, points in doc["comparators"].items():
        recorded = doc["matched_estimates"][c]
        check(recorded["control_dominates"] == [v["q"] for v in points if dominates(v, x)], c)
        check(recorded["candidate_dominates"] == [v["q"] for v in points if dominates(x, v)], c)
        for metric in metrics:
            result = match(x, points, metric)
            report = recorded["by_metric"][metric]
            check(result.keys() == report.keys(), "no extrapolation")
            for key, val in result.items():
                if isinstance(val, float):
                    check(math.isclose(val, report[key], rel_tol=1e-11, abs_tol=1e-9), key)
                else:
                    check(val == report[key], key)
    print("Frozen model, three pilot equivalences, byte counts and interpolation verified")


def run(*args, bad=False):
    p = subprocess.run([str(a) for a in args], capture_output=True, timeout=60)
    check(p.returncode == int(bad), (args, p.returncode, p.stderr.decode(errors="replace")))
    return p


def cli(xcodec, lab, stream):
    with tempfile.TemporaryDirectory() as d:
        t = Path(d)
        raw, base, refined, packed, before, short, new, restored, shown, other, corrupt = (
            t / name for name in ("input", "base", "refined", "packed", "before",
                                  "lab", "stream", "restored", "output", "other", "bad"))
        for w, h, n in ((32, 32, 1), (34, 50, 2), (66, 50, 10)):
            raw.write_bytes(bytes((x*x//11 + 7*y + 13*k + 41*p + ((x+2*k)*y)%9) & 255
                                  for k in range(n) for p in (0, 1, 2)
                                  for y in range(h if not p else h//2)
                                  for x in range(w if not p else w//2)))
            run(xcodec, "encode-super", raw, base, w, h, n, 24)
            run(xcodec, "refine", base, refined, raw)
            run(xcodec, "repack", refined, packed)
            run(xcodec, "decode", packed, before)
            run(lab, "fit", packed, before, raw, short)
            run(stream, "--large", "fit", packed, before, raw, new)
            check(new.read_bytes() == short.read_bytes(), "different capsule")
            run(stream, "--large", "extract", new, restored)
            check(restored.read_bytes() == packed.read_bytes(), "different recovery")
            for path in (raw, base, refined, packed, before, restored):
                path.unlink()
            run(stream, "--large", "decode", new, shown)
            run(lab, "decode", short, other)
            check(shown.read_bytes() == other.read_bytes(), "different reconstruction")
            data = new.read_bytes()
            run(stream, "--large", "decode", new, new, bad=True)
            check(new.read_bytes() == data, "overwrote input")
            for path in (short, new, shown, other):
                path.unlink()

        def geometry(w, h, count):
            b = bytearray(data)
            start = 20+int.from_bytes(b[12:16], "little")
            b[start+4:start+11] = struct.pack("<HH", w, h)+count.to_bytes(3, "little")
            struct.pack_into("<I", b, start+12, zlib.crc32(b[start:start+12]))
            struct.pack_into("<I", b, 8, zlib.crc32(b[start:]))
            return b

        # Recompute both CRCs to isolate the admission checks.
        for opts, shape in [((), (3840, 2160, 104)), (("--large",), (3840, 2160, 110)),
                            (("--large",), (4096, 2160, 10))]:
            corrupt.write_bytes(geometry(*shape))
            p = run(stream, *opts, "extract", corrupt, restored, bad=True)
            check(b"outside bounded GAL14 admission" in p.stderr, "wrong limit")
            check(not restored.exists(), "published invalid output")
        for bad in (data[:-1], data+b"x", data[:8]+bytes([data[8]^1])+data[9:],
                    data[:16]+bytes([data[16]^1])+data[17:]):
            corrupt.write_bytes(bad)
            run(stream, "--large", "decode", corrupt, shown, bad=True)
            check(not shown.exists(), "published invalid capsule")
    print("Synthetic streaming equivalence, extraction, limits, corruption and aliases passed")


if __name__ == "__main__":
    if len(sys.argv) == 2 and sys.argv[1] == "--numeric":
        evidence()
    elif len(sys.argv) == 4:
        cli(*(Path(x).resolve(strict=True) for x in sys.argv[1:]))
    else:
        raise SystemExit("usage: python3 test_stream.py --numeric | XCODEC CQA1 CQ_WINDOW")
