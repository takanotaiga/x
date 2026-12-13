#!/usr/bin/env python3
"""One locked exact center-ROI study. Separate source preparation, serial execution and report checking."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import resource
import subprocess
import time

CPU = 4
LIMIT = 4 * 1024**3
MAX_S = 1200
RAW_BYTES = 256 * 144 * 3 // 2 * 8
PUBLIC_MP4 = "2f2dadc34dd92d66dfad60d207edbb9f2924fa2002c5cd400fa7e644d9bcb2fd"
PINNED = {
    "ffmpeg": "51ed6e2755d9e0a99607670e0783784be02bde417c933e7fc41ec5693b450983",
    "gal7": "2f4518a2a2f20946f72f518c2bca4b2cd5a53fd7ea97c9323997cecd6be32e91",
    "gal10": "2bd471e28730d46dc90c0326a85e051ac0e3bdabc4b7923cd69e2b9e8282d3e4",
    "EncoderApp": "02c3f40102dfbbbf97d4ac97e19b7051178f5d82f43438d68ec4a1cd323cb336",
    "DecoderApp": "059abb77aaa2beb2711f1538398784aeaea7e4f189484c91ce7f5ea11cb1b1d1",
    "avmenc": "8f708347a0acebf9ef2aee3b8b0e326f89b4ba8d051e28f58a33a838b0cb2d8e",
    "avmdec": "89208c3724f507b5b7a2bce4c76830d3594065bf5a2e0e6f8594abddefe59389",
    "encoder_lowdelay_vtm.cfg": "ee8b7aa309d76245ad746b32011d84f921fa9f3fce9999accd8aaf93c6cb351e",
    "lossless/lossless.cfg": "cdee9a4d4be234b9a3570448b6eca6517c20ff453775ffb6d547b2a152c0cfc3",
}
EXTRACT = ("ffmpeg -nostdin -v error -xerror -threads 1 -noautorotate -i CLEAN_MP4 -map 0:v:0 "
           "-an -sn -dn -map_metadata -1 -map_chapters -1 -filter_threads 1 "
           "-vf crop=256:144:1792:1008,format=yuv420p -frames:v 8 -fps_mode passthrough "
           "-pix_fmt yuv420p -threads 1 -f rawvideo -n INPUT").split()
MODES = {
    "GAL7": {
        "role": "primary", "revision": "68ccb8e2a82d50ec6f84ccb8e5a3e71f4a971321",
        "encode": "gal7 encode-mix INPUT STREAM 256 144 8 0".split(),
        "decode": "gal7 decode STREAM OUTPUT".split(),
    },
    "VTM": {
        "role": "reference", "version": "JVET VTM 24.0 low-delay + lossless",
        "encode": ("EncoderApp -c encoder_lowdelay_vtm.cfg -c lossless/lossless.cfg "
                   "--InputBitDepth=8 --InternalBitDepth=8 --OutputBitDepth=8 --InputChromaFormat=420 "
                   "--TemporalFilter=0 -wdt 256 -hgt 144 -fr 30 -f 8 -i INPUT -b STREAM -o RECON").split(),
        "decode": "DecoderApp -b STREAM -o OUTPUT".split(),
    },
    "AV2": {
        "role": "reference", "version": "AVM 1.0.0 AV2 CPU-used 9, one pass",
        "encode": ("avmenc --codec=av2 --i420 --width=256 --height=144 --fps=30/1 --limit=8 "
                   "--input-bit-depth=8 --bit-depth=8 --passes=1 --threads=2 --cpu-used=9 --end-usage=q "
                   "--qp=0 --obu --disable-warning-prompt --lossless=1 -o STREAM INPUT").split(),
        "decode": "avmdec --i420 --output-bit-depth=8 --threads=2 -o OUTPUT STREAM".split(),
    },
    "GAL10": {
        "role": "secondary only", "revision": "2f30d28ad7257e4425dc564c6a973f553ea1165c",
        "encode": "gal10 encode-compact INPUT STREAM 256 144 8 0".split(),
        "decode": "gal10 decode STREAM OUTPUT".split(),
    },
}


def sha(path):
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def write(path, obj):
    tmp = path.with_suffix(".tmp")
    tmp.write_text(json.dumps(obj, indent=2, allow_nan=False) + "\n")
    tmp.replace(path)


def require(ok, problem):
    if not ok:
        raise ValueError(problem)


def plan(digest):
    return {
        "scope": "Previously seen demo. Unscaled center crop, first eight frames only. Not a 4K or full-sequence test.",
        "source_sha256": PUBLIC_MP4, "source_geometry": [3840, 2160], "fps": "30/1",
        "frame_indices": list(range(8)), "crop_xywh": [1792, 1008, 256, 144], "format": "8-bit I420",
        "raw_bytes": RAW_BYTES, "raw_sha256": digest, "ffmpeg_version": "7.1.6-0+deb13u1",
        "extract": EXTRACT, "binary_and_configuration_sha256": PINNED, "runner_sha256": sha(Path(__file__)),
        "order": list(MODES), "modes": MODES,
        "limits": {"cpu": CPU, "min_idle_fraction": 0.90, "min_available_bytes_exclusive": 6 * 1024**3,
                   "per_process_address_space_bytes": LIMIT, "per_mode_wall_seconds": MAX_S,
                   "serial": True, "retries": 0, "on_failure": "report failure and stop; later modes not run"},
        "rule": "Entire standalone stream including headers. Exact decoded bytes and SHA-256; also VTM encoder reconstruction. Negative delta means smaller than the named control. Do not select the best candidate.",
    }


def guard():
    def sample():
        with open("/proc/stat") as stat:
            row = next(line for line in stat if line.startswith(f"cpu{CPU} "))
        return list(map(int, row.split()[1:9]))
    before = sample()
    time.sleep(4)
    after = sample()
    idle = (after[3] - before[3]) / max(1, sum(after) - sum(before))
    with open("/proc/meminfo") as mem:
        available = 1024 * int(next(line.split()[1] for line in mem if line.startswith("MemAvailable:")))
    require(idle >= 0.90 and available > 6 * 1024**3, "resource guard")
    require(os.sched_getaffinity(0) == {CPU} and resource.getrlimit(resource.RLIMIT_AS) == (LIMIT, LIMIT),
            "resource guard")
    return {"idle_fraction": idle, "available_bytes": available}


def invoke(cmd, files, cwd, deadline):
    t0 = time.monotonic()
    if t0 >= deadline:
        raise subprocess.TimeoutExpired(cmd[0], MAX_S)
    with (cwd / "private.log").open("ab") as f:
        subprocess.run([files.get(x, x) for x in cmd], cwd=cwd, check=True, timeout=deadline-t0,
                       stdin=subprocess.DEVNULL, stdout=f, stderr=subprocess.STDOUT)
    return round(time.monotonic() - t0, 6)


def check_tools(files):
    for role, expected in PINNED.items():
        require(sha(files[role]) == expected, "unrecognized binary or configuration: " + role)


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
        require(header == b"GAL" + bytes([int(name[3:]), 0, 1, 144, 0, 8, 0, 0, 0]), "wrong Gale profile")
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


def deltas(points):
    return {x: {r: 100 * (points[x]["bytes"] / points[r]["bytes"] - 1)
                for r in ("VTM", "AV2") if points[r]["status"] == "exact"}
            for x in ("GAL7", "GAL10") if points[x]["status"] == "exact"}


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
        require(row["bytes"] > 0 and 0 <= row["encode_s"] + row["decode_s"] <= MAX_S, "size or time")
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
    raw, manifest, result = (work / f for f in ("ref.yuv", "roi-exact-plan.json", "roi-exact-results.json"))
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
