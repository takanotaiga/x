#!/usr/bin/env python3
"""Locked unscaled 512×288 ROI, frame indices 48 through 55 of the previously seen source."""
import argparse
import copy
import json
import os
from pathlib import Path
import re
import resource
import struct
import subprocess
import time

import roi_exact as first
from roi_exact import (CPU, LIMIT, MAX_S, PUBLIC_MP4, check_tools, deltas, invoke,
                       require, sha, write)


FIRST_SHA = "f85686d4c8b22c42ad125d7fa265604f1eb14c2db8622ce4e21845624d2aa519"
X, Y, W, H, START, STOP = 832, 576, 512, 288, 48, 56
FRAMES = STOP - START
RAW_BYTES = W * H * 3 // 2 * FRAMES
IDLE_SECONDS = 12
EXTRACT = first.EXTRACT.copy()
EXTRACT[EXTRACT.index("-vf") + 1] = (
    f"trim=start_frame={START}:end_frame={STOP},setpts=PTS-STARTPTS,"
    f"crop={W}:{H}:{X}:{Y},format=yuv420p"
)
# Same releases, roles, flags and frame count as the first study. Change geometry only.
MODES = copy.deepcopy(first.MODES)
for mode in MODES.values():
    dims = {"256": str(W), "144": str(H), "--width=256": f"--width={W}", "--height=144": f"--height={H}"}
    mode["encode"] = [dims.get(x, x) for x in mode["encode"]]


def plan(digest):
    require(sha(Path(first.__file__)) == FIRST_SHA, "changed first-study helper")
    require(re.fullmatch("[a-f0-9]{64}", digest), "invalid SHA-256")
    data = first.plan(digest)
    data.update(
        scope="Predeclared unscaled spatial and temporal crop of the same previously seen demo. Not a full frame, 4K or independent-source evaluation.",
        crop_xywh=[X, Y, W, H], frame_indices=list(range(START, STOP)), raw_bytes=RAW_BYTES,
        extract=EXTRACT, modes=MODES, runner_sha256=sha(Path(__file__)), roi_exact_sha256=FIRST_SHA,
    )
    data["limits"]["idle_check_seconds"] = IDLE_SECONDS
    return data


def guard():
    def sample():
        with open("/proc/stat") as stat:
            row = next(line for line in stat if line.startswith(f"cpu{CPU} "))
        return list(map(int, row.split()[1:9]))
    before = sample()
    time.sleep(IDLE_SECONDS)
    after = sample()
    idle = (after[3] - before[3]) / max(1, sum(after) - sum(before))
    with open("/proc/meminfo") as mem:
        available = 1024 * int(next(line.split()[1] for line in mem if line.startswith("MemAvailable:")))
    require(idle >= 0.90 and available > 6 * 1024**3, "resource guard")
    require(os.sched_getaffinity(0) == {CPU} and resource.getrlimit(resource.RLIMIT_AS) == (LIMIT, LIMIT),
            "resource guard")
    return {"idle_fraction": idle, "available_bytes": available}


def measure(name, tools, raw, digest):
    conditions = guard()
    cfg = MODES[name]
    directory = raw.parent / name
    directory.mkdir()
    stream, decoded, recon = (directory / leaf for leaf in ("coded.bin", "decoded.yuv", "recon.yuv"))
    files = {**tools, "INPUT": raw, "STREAM": stream, "OUTPUT": decoded, "RECON": recon}
    check_tools(tools)
    require(sha(raw) == digest, "input changed")
    deadline = time.monotonic() + MAX_S
    encode_s = invoke(cfg["encode"], files, directory, deadline)
    require(stream.stat().st_size > 0, "empty bitstream")
    if name in ("GAL7", "GAL10"):
        with stream.open("rb") as src:
            header = src.read(12)
        require(header == b"GAL" + struct.pack("<BHHI", int(name[3:]), W, H, FRAMES), "wrong Gale profile")
    point = {"guard": conditions, "encode_s": encode_s, "bytes": stream.stat().st_size,
             "encoded_sha256": sha(stream)}
    if name == "VTM":
        require(recon.read_bytes() == raw.read_bytes(), "VTM reconstruction mismatch")
        point["recon_sha256"] = sha(recon)
    # Separate decoder process: no source or base stream argument.
    point["decode_s"] = invoke(cfg["decode"], files, directory, deadline)
    require(time.monotonic() <= deadline, "mode deadline exceeded")
    require(decoded.read_bytes() == raw.read_bytes() and sha(decoded) == digest, "independent decode mismatch")
    require(sha(raw) == digest and sha(stream) == point["encoded_sha256"], "input or stream changed")
    check_tools(tools)
    point.update(status="exact", decoded_sha256=digest, decoded_bytes=decoded.stat().st_size)
    return point


def verify(manifest, result):
    locked = json.loads(manifest.read_text())
    doc = json.loads(result.read_text())
    require(locked == plan(locked["raw_sha256"]) and doc["plan_sha256"] == sha(manifest), "plan changed")
    pts = doc["points"]
    require(list(pts) == list(MODES), "unexpected mode order")
    ended = False
    for name, row in pts.items():
        if ended:
            require(row == {"status": "not_run"}, "attempt after failure")
            continue
        if row["status"] != "exact":
            require(row["status"] in ("timeout", "guard_failed", "failed"), "unknown failure")
            ended = True
            continue
        require(row["decoded_sha256"] == locked["raw_sha256"] and row["decoded_bytes"] == RAW_BYTES,
                "inconsistent decode record")
        if name == "VTM":
            require(row["recon_sha256"] == locked["raw_sha256"], "inconsistent reconstruction record")
        require(row["guard"]["available_bytes"] > 6 * 1024**3 and row["guard"]["idle_fraction"] >= .9,
                "out-of-policy resources")
        require(re.fullmatch("[a-f0-9]{64}", row["encoded_sha256"]), "invalid coded digest")
        require(type(row["bytes"]) is int and row["bytes"] > 0 and min(row["encode_s"], row["decode_s"]) >= 0
                and row["encode_s"] + row["decode_s"] <= MAX_S, "size or time")
    require(doc["rate_delta_pct"] == deltas(pts), "inconsistent deltas")


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("phase", choices=("prepare", "evaluate", "verify"))
    p.add_argument("work", type=Path)
    p.add_argument("--source", type=Path, help="only for prepare: hash-pinned clean MP4")
    p.add_argument("--ffmpeg", type=Path, default=Path("/usr/bin/ffmpeg"))
    for key in ("gal7", "gal10", "bin-dir", "cfg-dir"):
        p.add_argument("--" + key, type=Path)
    a = p.parse_args()
    work = a.work.resolve()
    raw, manifest, result = (work / f for f in ("ref.yuv", "roi-spacetime-plan.json", "roi-spacetime-results.json"))
    if a.phase == "verify":
        verify(manifest, result)
        return
    os.sched_setaffinity(0, {CPU})
    resource.setrlimit(resource.RLIMIT_AS, (LIMIT, LIMIT))
    tools = {"ffmpeg": a.ffmpeg.resolve(), "gal7": a.gal7.resolve(), "gal10": a.gal10.resolve()}
    for tool in ("EncoderApp", "DecoderApp", "avmenc", "avmdec"):
        tools[tool] = (a.bin_dir / tool).resolve()
    for cfg in ("encoder_lowdelay_vtm.cfg", "lossless/lossless.cfg"):
        tools[cfg] = (a.cfg_dir / cfg).resolve()
    check_tools(tools)
    require(sha(Path(first.__file__)) == FIRST_SHA, "changed helper")
    if a.phase == "prepare":
        guard()
        require(sha(a.source) == PUBLIC_MP4, "not the fixed video-only input")
        work.mkdir(parents=True, exist_ok=False)
        invoke(EXTRACT, {**tools, "CLEAN_MP4": a.source.resolve(), "INPUT": raw}, work, time.monotonic()+MAX_S)
        require(raw.stat().st_size == RAW_BYTES, "invalid crop length")
        write(manifest, plan(sha(raw)))
        print("plan SHA-256", sha(manifest), "raw SHA-256", sha(raw), flush=True)
        return
    digest = sha(raw)
    require(raw.stat().st_size == RAW_BYTES and plan(digest) == json.loads(manifest.read_text()),
            "reference, tooling or plan changed")
    (work / "started.lock").touch(exist_ok=False)
    rows = {name: {"status": "not_run"} for name in MODES}
    for name in MODES:
        try:
            rows[name] = measure(name, tools, raw, digest)
        except subprocess.TimeoutExpired:
            rows[name] = {"status": "timeout"}
        except (OSError, ValueError, subprocess.CalledProcessError) as exc:
            status = {"resource guard": "guard_failed", "mode deadline exceeded": "timeout"}.get(str(exc), "failed")
            rows[name] = {"status": status}
        print(name, rows[name], flush=True)
        if rows[name]["status"] != "exact":
            break
    write(result, {"plan_sha256": sha(manifest), "points": rows, "rate_delta_pct": deltas(rows)})
    verify(manifest, result)
    require(all(row["status"] == "exact" for row in rows.values()), "incomplete study")


if __name__ == "__main__":
    main()
