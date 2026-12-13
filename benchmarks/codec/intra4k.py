#!/usr/bin/env python3
"""One hard-capped, serial, lossless first-picture probe. Linux only; no temporal claims."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import resource
import signal
import struct
import subprocess
import time

W, H = 3840, 2160
RAW_BYTES = W * H * 3 // 2
CPU = 4
ADDRESS_LIMIT = 4 * 1024**3
MIN_AVAILABLE = 6 * 1024**3
MAX_WALL, CHILD_CUTOFF = 3600, 3540
PLAN = "intra4k-plan.json"
RESULT = "intra4k-results.json"
SOURCE = "2f2dadc34dd92d66dfad60d207edbb9f2924fa2002c5cd400fa7e644d9bcb2fd"
PINS = {
    "ffmpeg": "51ed6e2755d9e0a99607670e0783784be02bde417c933e7fc41ec5693b450983",
    "gal7": "2f4518a2a2f20946f72f518c2bca4b2cd5a53fd7ea97c9323997cecd6be32e91",
    "EncoderApp": "02c3f40102dfbbbf97d4ac97e19b7051178f5d82f43438d68ec4a1cd323cb336",
    "DecoderApp": "059abb77aaa2beb2711f1538398784aeaea7e4f189484c91ce7f5ea11cb1b1d1",
    "encoder_lowdelay_vtm.cfg": "ee8b7aa309d76245ad746b32011d84f921fa9f3fce9999accd8aaf93c6cb351e",
    "lossless/lossless.cfg": "cdee9a4d4be234b9a3570448b6eca6517c20ff453775ffb6d547b2a152c0cfc3",
}
STAGES = {
    "extract": ("ffmpeg -nostdin -v error -xerror -threads 1 -noautorotate -i CLEAN_MP4 -map 0:v:0 "
                "-an -sn -dn -map_metadata -1 -map_chapters -1 -filter_threads 1 "
                "-vf format=yuv420p -frames:v 1 -fps_mode passthrough -pix_fmt yuv420p "
                "-threads 1 -f rawvideo -n INPUT").split(),
    "GAL7_encode": "gal7 encode-mix INPUT GAL_STREAM 3840 2160 1 0".split(),
    "GAL7_decode": "gal7 decode GAL_STREAM GAL_OUTPUT".split(),
    "VTM_encode": ("EncoderApp -c encoder_lowdelay_vtm.cfg -c lossless/lossless.cfg "
                   "--InputBitDepth=8 --InternalBitDepth=8 --OutputBitDepth=8 --InputChromaFormat=420 "
                   "--TemporalFilter=0 -wdt 3840 -hgt 2160 -fr 30 -f 1 -i INPUT -b VTM_STREAM -o RECON").split(),
    "VTM_decode": "DecoderApp -b VTM_STREAM -o VTM_OUTPUT".split(),
}
PICTURE = {"picture_count": 1, "poc": 0, "slice_type": "I"}


def require(ok, reason):
    if not ok:
        raise ValueError(reason)


def sha(path):
    with path.open("rb") as handle:
        return hashlib.file_digest(handle, "sha256").hexdigest()


def write(path, data):
    tmp = path.with_suffix(".tmp")
    tmp.write_text(json.dumps(data, indent=2, allow_nan=False) + "\n")
    tmp.replace(path)


def plan(digest):
    require(re.fullmatch("[0-9a-f]{64}", digest), "invalid raw hash")
    return {
        "scope": "One full-raster first picture only. No temporal compression, other pictures or source generalization.",
        "source_sha256": SOURCE, "frame_index": 0, "width": W, "height": H, "fps": "30/1", "format": "8-bit I420",
        "raw_bytes": RAW_BYTES, "raw_sha256": digest, "runner_sha256": sha(Path(__file__)),
        "versions": {"ffmpeg": "7.1.6-0+deb13u1", "GAL7": "68ccb8e2a82d50ec6f84ccb8e5a3e71f4a971321",
                     "VTM": "JVET VTM 24.0 low-delay + lossless, single picture"},
        "binary_and_configuration_sha256": PINS, "order": list(STAGES), "commands": STAGES,
        "limits": {"cpu": CPU, "idle_seconds_before_each_command": 12, "min_idle_fraction": 0.9,
                   "min_available_bytes_exclusive": MIN_AVAILABLE, "per_process_address_space_bytes": ADDRESS_LIMIT,
                   "overall_seconds_including_extraction": MAX_WALL, "child_cutoff_seconds": CHILD_CUTOFF,
                   "serial": True, "retries": 0, "on_failure": "stop; no size comparison"},
        "measurement": "Linux wait4 per child, ru_maxrss in KiB. Wall seconds use a common monotonic origin.",
        "rule": "Complete standalone files. Require one VTM I picture at POC 0, byte-exact reconstruction and independent decodes. Negative delta means GAL7 is smaller.",
    }


def check_picture(log):
    lines = re.findall(r"\bPOC\s+(-?\d+)\s+LId:[^\r\n]*?\b([a-zA-Z])-SLICE\b", log)
    require(len(re.findall(r"\bPOC\s+-?\d+\s+LId:", log)) == 1 and
            len(lines) == 1 and lines[0][0] == "0" and lines[0][1].upper() == "I", "not one I picture")
    return PICTURE


def guard(origin, row):
    def sample():
        with open("/proc/stat") as stat:
            return list(map(int, next(line for line in stat if line.startswith(f"cpu{CPU} ")).split()[1:9]))
    require(time.monotonic() - origin + 12 < CHILD_CUTOFF, "timeout")
    a = sample()
    time.sleep(12)
    b = sample()
    idle = (b[3] - a[3]) / max(1, sum(b) - sum(a))
    with open("/proc/meminfo") as mem:
        available = 1024 * int(next(line.split()[1] for line in mem if line.startswith("MemAvailable:")))
    row["guard"] = {"idle_fraction": idle, "available_bytes": available}
    require(idle >= 0.9 and available > MIN_AVAILABLE, "guard_failed")
    require(os.sched_getaffinity(0) == {CPU} and
            resource.getrlimit(resource.RLIMIT_AS) == (ADDRESS_LIMIT, ADDRESS_LIMIT), "guard_failed")


def launch(stage, tools, work, origin, row):
    guard(origin, row)
    log = work / (stage + ".log")
    with log.open("xb") as dest:
        start = time.monotonic()
        require(start < origin + CHILD_CUTOFF, "timeout")
        row["start_s"] = round(start - origin, 6)
        proc = subprocess.Popen([tools.get(x, x) for x in STAGES[stage]], stdin=subprocess.DEVNULL,
                                stdout=dest, stderr=subprocess.STDOUT, cwd=work)
        while True:
            pid, code, usage = os.wait4(proc.pid, os.WNOHANG)
            if pid:
                break
            if time.monotonic() >= origin + CHILD_CUTOFF:
                try:
                    os.kill(proc.pid, signal.SIGKILL)
                except ProcessLookupError:
                    pass
                _, code, usage = os.wait4(proc.pid, 0)
                break
            time.sleep(0.02)
        proc.returncode = os.waitstatus_to_exitcode(code)
        end = time.monotonic()
        row.update(wall_s=round(end - start, 6), peak_rss_kib=usage.ru_maxrss, exit_code=proc.returncode)
        require(end < origin + CHILD_CUTOFF, "timeout")
        require(proc.returncode == 0, "nonzero_exit")
    if stage.startswith("VTM_"):
        row["picture"] = check_picture(log.read_text(errors="replace"))


def exact(path, raw, digest, row):
    require(path.stat().st_size == RAW_BYTES and sha(path) == digest and
            path.read_bytes() == raw.read_bytes(), "sample mismatch")
    row.update(output_bytes=RAW_BYTES, output_sha256=digest)


def inspect(stage, files, row, digest):
    raw = files["INPUT"]
    if stage == "extract":
        require(raw.stat().st_size == RAW_BYTES, "wrong extraction length")
        digest = sha(raw)
        row.update(output_bytes=RAW_BYTES, output_sha256=digest)
        return digest
    require(sha(raw) == digest, "changed input")
    mode, action = stage.split("_")
    prefix = "GAL" if mode == "GAL7" else "VTM"
    stream = files[prefix + "_STREAM"]
    if action == "encode":
        if mode == "GAL7":
            with stream.open("rb") as fd:
                require(fd.read(12) == b"GAL" + struct.pack("<BHHI", 7, W, H, 1), "wrong GAL7 header")
        else:
            exact(files["RECON"], raw, digest, row)
        require(stream.stat().st_size > 0, "empty stream")
        row.update(stream_bytes=stream.stat().st_size, stream_sha256=sha(stream))
    else:
        exact(files[prefix + "_OUTPUT"], raw, digest, row)
        row["input_stream_sha256"] = sha(stream)
    return digest


def rate(rows):
    return 100 * (rows["GAL7_encode"]["stream_bytes"] / rows["VTM_encode"]["stream_bytes"] - 1)


def verify(work):
    doc = json.loads((work / RESULT).read_text())
    points = doc["stages"]
    require(list(points) == list(STAGES), "command order")
    manifest = work / PLAN
    raw = None
    if manifest.exists():
        frozen = json.loads(manifest.read_text())
        raw = frozen["raw_sha256"]
        require(frozen == plan(raw) and doc["plan_sha256"] == sha(manifest), "wrong plan")
    require(0 <= doc["total_wall_s"] <= MAX_WALL, "watchdog")
    ended, previous = False, 0
    for name, row in points.items():
        if ended:
            require(row == {"status": "not_run"}, "continued after failure")
            continue
        if row["status"] != "ok":
            require(row["status"] in ("failed", "timeout", "guard_failed", "nonzero_exit"), "unknown status")
            ended = True
            continue
        require(row["exit_code"] == 0 and row["peak_rss_kib"] > 0 and row["wall_s"] > 0, "process record")
        require(row["guard"]["available_bytes"] > MIN_AVAILABLE and
                0.9 <= row["guard"]["idle_fraction"] <= 1, "guard")
        require(row["start_s"] >= previous + 11.99, "guard or serial order")
        previous = row["start_s"] + row["wall_s"]
        require(previous <= CHILD_CUTOFF + 0.000002 and previous <= doc["total_wall_s"] + 0.000002, "cutoff")
        if name.startswith("VTM_"):
            require(row["picture"] == PICTURE, "picture")
        if name != "GAL7_encode":
            require(raw and row["output_sha256"] == raw and row["output_bytes"] == RAW_BYTES, "sample record")
        if name.endswith("_encode"):
            require(type(row["stream_bytes"]) is int and row["stream_bytes"] > 0 and
                    re.fullmatch("[0-9a-f]{64}", row["stream_sha256"]), "stream")
        if name.endswith("_decode"):
            require(row["input_stream_sha256"] == points[name.replace("decode", "encode")]["stream_sha256"],
                    "different coded stream")
    require(doc["status"] == ("incomplete" if ended else "exact"), "outcome")
    require(doc["gal7_vs_vtm_pct"] == (None if ended else rate(points)), "delta")


def run(a):
    origin = time.monotonic()
    signal.signal(signal.SIGALRM, signal.SIG_DFL)
    signal.setitimer(signal.ITIMER_REAL, MAX_WALL - (time.monotonic() - origin))
    os.sched_setaffinity(0, {CPU})
    resource.setrlimit(resource.RLIMIT_AS, (ADDRESS_LIMIT, ADDRESS_LIMIT))
    resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
    os.umask(0o077)
    work = a.work.resolve()
    work.mkdir(parents=True, exist_ok=False)
    tools = {"ffmpeg": a.ffmpeg.resolve(), "gal7": a.gal7.resolve(), "CLEAN_MP4": a.source.resolve()}
    for key in ("EncoderApp", "DecoderApp"):
        tools[key] = (a.bin_dir / key).resolve()
    for key in ("encoder_lowdelay_vtm.cfg", "lossless/lossless.cfg"):
        tools[key] = (a.cfg_dir / key).resolve()
    for key in ("INPUT", "GAL_STREAM", "GAL_OUTPUT", "VTM_STREAM", "VTM_OUTPUT", "RECON"):
        tools[key] = work / key
    rows = {key: {"status": "not_run"} for key in STAGES}
    digest = frozen_sha = None
    for stage, row in rows.items():
        try:
            for k, expected in PINS.items():
                require(sha(tools[k]) == expected, "tool changed")
            if stage == "extract":
                require(sha(tools["CLEAN_MP4"]) == SOURCE, "source changed")
            else:
                require(sha(tools["INPUT"]) == digest and sha(work / PLAN) == frozen_sha and
                        plan(digest) == json.loads((work / PLAN).read_text()), "plan changed")
            launch(stage, tools, work, origin, row)
            digest = inspect(stage, tools, row, digest)
            if stage.endswith("_decode"):
                require(row["input_stream_sha256"] == rows[stage.replace("decode", "encode")]["stream_sha256"],
                        "changed stream")
            if stage == "extract":
                write(work / PLAN, plan(digest))
                frozen_sha = sha(work / PLAN)
                print("FROZEN", frozen_sha, "RAW", digest, flush=True)
            row["status"] = "ok"
        except (ValueError, OSError, StopIteration, subprocess.SubprocessError) as exc:
            row["status"] = str(exc) if str(exc) in ("timeout", "guard_failed", "nonzero_exit") else "failed"
        print(stage, row, flush=True)
        if row["status"] != "ok":
            break
    complete = all(r["status"] == "ok" for r in rows.values())
    write(work / RESULT, {"plan_sha256": frozen_sha, "stages": rows, "total_wall_s": round(time.monotonic()-origin, 6),
                          "status": "exact" if complete else "incomplete", "gal7_vs_vtm_pct": rate(rows) if complete else None})
    verify(work)
    return 0 if complete else 1


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("phase", choices=("run", "verify"))
    p.add_argument("work", type=Path)
    p.add_argument("--ffmpeg", type=Path, default=Path("/usr/bin/ffmpeg"))
    for key in ("source", "gal7", "bin-dir", "cfg-dir"):
        p.add_argument("--" + key, type=Path)
    a = p.parse_args()
    if a.phase == "verify":
        verify(a.work)
        return 0
    return run(a)


if __name__ == "__main__":
    raise SystemExit(main())
