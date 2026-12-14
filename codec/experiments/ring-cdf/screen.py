#!/usr/bin/env python3
"""Single sealed screen. By default replays saved seeds; --draw writes new ones."""
import argparse
import hashlib
import json
import math
from pathlib import Path
import secrets
import struct
import subprocess
from tempfile import TemporaryDirectory
import zlib

from stimulus import W, H, FRAMES, FAMILIES, scene


def require(value, message):
    if not value:
        raise RuntimeError(message)


def sha(data):
    return hashlib.sha256(data).hexdigest()


def encode(exe, command, pixels):
    with TemporaryDirectory() as wd:
        src = Path(wd) / "input.yuv"
        src.write_bytes(pixels)
        subprocess.run([exe, command, "input.yuv", "stream.x", str(W), str(H),
                        str(FRAMES), "0"], cwd=wd, check=True)
        return (Path(wd) / "stream.x").read_bytes()


def decode(exe, stream):
    # No input file persists after encode(); this decoder receives only
    # the stream and its requested output path in a new working directory.
    with TemporaryDirectory() as wd:
        (Path(wd) / "stream.x").write_bytes(stream)
        subprocess.run([exe, "decode", "stream.x", "output.yuv"], cwd=wd, check=True)
        return (Path(wd) / "output.yuv").read_bytes()


def inspect(stream):
    require(stream[:3] == b"GAL", "magic")
    require(struct.unpack_from("<HH", stream, 4) == (W, H), "shape")
    require(int.from_bytes(stream[8:11], "little") == FRAMES and stream[11] == 0, "format")
    require(struct.unpack_from("<I", stream, 12)[0] == zlib.crc32(stream[:12]), "header CRC")
    sizes = []
    pos = 16
    for _ in range(FRAMES):
        size, crc = struct.unpack_from("<II", stream, pos)
        pos += 8
        data = stream[pos:pos+size]
        require(size >= 5 and len(data) == size and zlib.crc32(data) == crc, "packet")
        sizes.append(size)
        pos += size
    require(pos == len(stream), "trailing bytes")
    return {"bytes": pos, "profile": stream[3], "payload_bytes": sizes, "sha256": sha(stream)}


def summarize(rows):
    require(len(rows) == len(FAMILIES)*2, "incomplete screen")
    controls = ("M", "B")
    totals = {name: sum(row[name]["bytes"] for row in rows) for name in ("M", "B", "R", "S")}
    gains = {}
    worst = {}
    for ctrl in controls:
        ratios = [r["R"]["bytes"]/r[ctrl]["bytes"] for r in rows]
        gains[ctrl] = 100*(1-math.prod(ratios)**(1/len(rows)))
        worst[ctrl] = 100*(max(ratios)-1)
    wins = [f for f in FAMILIES if all(
        row["R"]["bytes"] < min(row[c]["bytes"] for c in controls)
        for row in rows if row["family"] == f)]
    # Compare gate thresholds with integers, independently of display rounding.
    def threshold(ctrl):
        return (math.prod(100*r["R"]["bytes"] for r in rows) <=
                math.prod(98*r[ctrl]["bytes"] for r in rows)
                and all(100*r["R"]["bytes"] <= 102*r[ctrl]["bytes"] for r in rows))
    return {"total_bytes": totals, "uncapped_geomean_saving_pct": gains,
            "uncapped_worst_change_pct": worst, "wins_both_seeds_vs_both": wins,
            "safe_picked_R": sum(r["S"]["profile"] == 240 for r in rows),
            "pass": all(threshold(c) for c in controls) and len(wins) >= 3}


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("binary_dir", type=Path)
    parser.add_argument("seeds", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--draw", action="store_true")
    args = parser.parse_args()
    if args.draw:
        with args.seeds.open("x") as f:
            json.dump([str(secrets.randbits(63)) for _ in range(2)], f)
            f.write("\n")
    seeds = json.loads(args.seeds.read_text())
    require(len(set(seeds)) == len(seeds) == 2, "invalid seeds")
    exe = args.binary_dir.resolve()
    original, patched, portable = (exe / name for name in ("original", "ring", "portable"))
    cases = []
    for seed in seeds:
        for family in FAMILIES:
            pixels = scene(family, int(seed))
            row = {"family": family, "seed": seed, "input_bytes": len(pixels),
                   "input_sha256": sha(pixels)}
            jobs = {"M": (original, "encode-mix"), "B": (original, "encode-best"),
                    "R": (patched, "encode-ring"), "S": (patched, "encode-ring-safe")}
            streams = {k: encode(b, cmd, pixels) for k, (b, cmd) in jobs.items()}
            require(encode(patched, "encode-mix", pixels) == streams["M"], "changed GAL7")
            require(streams["M"][3] == 7 and streams["R"][3] == 240, "profile mismatch")
            require(len(streams["B"]) <= len(streams["M"]), "bad control selector")
            require(streams["S"] == min((streams["B"], streams["R"]), key=len), "unsafe selector")
            for k, (binary, _) in jobs.items():
                row[k] = inspect(streams[k])
                decoded = decode(binary, streams[k])
                require(decoded == pixels, "non-exact " + k)
                row[k]["decoded_sha256"] = sha(decoded)
            require(decode(portable, streams["R"]) == pixels, "portable mismatch")
            row["portable_R_exact"] = row["patched_M_identical"] = True
            cases.append(row)
            print(family, seed, "validated", flush=True)
    report = {"cases": cases, "summary": summarize(cases)}
    with args.output.open("x") as f:
        json.dump(report, f, indent=2)
        f.write("\n")
    print(json.dumps(report["summary"], indent=2))


if __name__ == "__main__":
    main()
