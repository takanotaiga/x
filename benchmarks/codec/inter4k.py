#!/usr/bin/env python3
"""One serial, bounded, two-picture lossless temporal probe. Linux only."""
import argparse
import copy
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

import intra4k as first
from intra4k import (ADDRESS_LIMIT, CPU, H, MIN_AVAILABLE, PINS, SOURCE, W,
                     require, sha, write)

HELPER_SHA = "a397a56e2cf7e7fc78b226d4fc959480dda7f6f4bc0f3090d308de2552998a54"
FRAME0_SHA = "0714b790ba15e1a55564f12de8cb97c60a7bbfb7f4306120ce89d206c8fd49e2"
FRAME_BYTES = W * H * 3 // 2
RAW_BYTES = FRAME_BYTES * 2
MAX_WALL, CHILD_CUTOFF = 7200, 7140
PLAN = "inter4k-plan.json"
RESULT = "inter4k-results.json"
STAGES = copy.deepcopy(first.STAGES)
STAGES["extract"][STAGES["extract"].index("-frames:v") + 1] = "2"
STAGES["GAL7_encode"][-2] = "2"
STAGES["VTM_encode"][STAGES["VTM_encode"].index("-f") + 1] = "2"


def plan(digest, frames):
    require(sha(Path(first.__file__)) == HELPER_SHA, "helper changed")
    require(len(frames) == 2 and frames[0] == FRAME0_SHA and re.fullmatch("[0-9a-f]{64}", frames[1]),
            "unexpected frame digests")
    doc = first.plan(digest)
    doc.update(
        scope="Full raster, frame indices 0 and 1 only. Not a complete GOP or sequence. An active reference list cannot establish block-level motion use.",
        frame_indices=[0, 1], raw_bytes=RAW_BYTES, frame_bytes=FRAME_BYTES, frame_sha256=frames,
        runner_sha256=sha(Path(__file__)), intra4k_sha256=HELPER_SHA,
        order=list(STAGES), commands=STAGES,
        rule="Complete standalone files only after per-frame and joint exact decodes, exact VTM reconstruction and matching VTM encoder/decoder reports: POC0 I, POC1 P/B with active reference POC0. Negative delta means GAL7 is smaller.",
    )
    del doc["frame_index"]
    doc["versions"]["VTM"] = "JVET VTM 24.0 low-delay + lossless, two pictures"
    doc["limits"].update(overall_seconds_including_extraction=MAX_WALL, child_cutoff_seconds=CHILD_CUTOFF)
    return doc


def check_records(records):
    require(len(records) == 2, "expected two VTM pictures")
    for index, item in enumerate(records):
        require(item["poc"] == index and item["slice_type"] in (("I",) if index == 0 else ("B", "P")),
                "unexpected POC or type")
        refs = item["L0"] + item["L1"]
        require((index == 0 and not refs) or (index == 1 and refs and all(type(x) is int and x == 0 for x in refs)),
                "active reference mismatch")


def pictures(log):
    records = []
    for line in log.splitlines():
        if not re.search(r"\bPOC\s+-?\d+\s+LId:", line):
            continue
        match = re.search(r"\bPOC\s+(-?\d+)\s+LId:\s+0\s+TId:\s+\d+.*?\b([IPBipb])-SLICE\b", line)
        require(match is not None, "invalid POC report")
        lists = re.findall(r"\[L([01])([^\]]*)\]", line)
        require([key for key, _ in lists] == ["0", "1"], "missing lists")
        item = {"poc": int(match.group(1)), "slice_type": match.group(2).upper()}
        for key, data in lists:
            tokens = data.split()
            require(all(re.fullmatch(r"0c?", tok) for tok in tokens), "foreign reference")
            item["L" + key] = [0 for _ in tokens]
        records.append(item)
    check_records(records)
    return records


def progress(stage, child, work, origin):
    # Private heartbeat, not benchmark evidence. No paths, samples or live stream sizes.
    doc = {"stage": stage, "elapsed_s": round(time.monotonic() - origin, 1)}
    try:
        data = Path(f"/proc/{child.pid}/status").read_text()
        for label in ("VmPeak", "VmHWM"):
            m = re.search(r"^" + label + r":\s+(\d+) kB", data, re.M)
            if m:
                doc[label + "_kib"] = int(m.group(1))
    except OSError:
        pass
    write(work / "progress.json", doc)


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
        next_check = start + 60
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
            if time.monotonic() >= next_check:
                try:
                    progress(stage, proc, work, origin)
                except OSError:
                    pass
                next_check += 60
            time.sleep(0.02)
        proc.returncode = os.waitstatus_to_exitcode(code)
        end = time.monotonic()
        row.update(wall_s=round(end - start, 6), peak_rss_kib=usage.ru_maxrss, exit_code=proc.returncode)
        require(end < origin + CHILD_CUTOFF, "timeout")
        require(proc.returncode == 0, "nonzero_exit")
    if stage.startswith("VTM_"):
        row["pictures"] = pictures(log.read_text(errors="replace"))


def frame_hashes(path):
    require(path.stat().st_size == RAW_BYTES, "length mismatch")
    with path.open("rb") as f:
        frames = [hashlib.sha256(f.read(FRAME_BYTES)).hexdigest() for _ in range(2)]
    require(frames[0] == FRAME0_SHA, "first frame differs from native single-picture study")
    return frames


def exact(path, raw, digest, row):
    require(path.stat().st_size == RAW_BYTES and sha(path) == digest and
            path.read_bytes() == raw.read_bytes(), "sample mismatch")
    frames = frame_hashes(path)
    require(frames == frame_hashes(raw), "frame mismatch")
    row.update(output_bytes=RAW_BYTES, output_sha256=digest, output_frame_sha256=frames)


def inspect(stage, files, row, digest):
    raw = files["INPUT"]
    if stage == "extract":
        require(raw.stat().st_size == RAW_BYTES, "wrong extraction length")
        digest = sha(raw)
        row.update(output_bytes=RAW_BYTES, output_sha256=digest, output_frame_sha256=frame_hashes(raw))
        return digest
    require(sha(raw) == digest, "changed input")
    mode, action = stage.split("_")
    prefix = "GAL" if mode == "GAL7" else "VTM"
    stream = files[prefix + "_STREAM"]
    if action == "encode":
        if mode == "GAL7":
            with stream.open("rb") as fd:
                require(fd.read(12) == b"GAL" + struct.pack("<BHHI", 7, W, H, 2), "wrong GAL7 header")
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
        require(frozen == plan(raw, frozen["frame_sha256"]) and doc["plan_sha256"] == sha(manifest), "wrong plan")
    require(0 <= doc["total_wall_s"] <= MAX_WALL, "watchdog")
    ended, previous = False, 0
    if doc["status"] != "exact":
        require(all("stream_bytes" not in item for item in points.values()), "size on incomplete run")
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
            check_records(row["pictures"])
            if name == "VTM_decode":
                require(row["pictures"] == points["VTM_encode"]["pictures"], "VTM reports disagree")
        if name != "GAL7_encode":
            require(raw and row["output_sha256"] == raw and row["output_bytes"] == RAW_BYTES and
                    row["output_frame_sha256"] == frozen["frame_sha256"], "sample record")
        if name.endswith("_encode"):
            if doc["status"] == "exact":
                require(type(row["stream_bytes"]) is int and row["stream_bytes"] > 0, "stream length")
            require(re.fullmatch("[0-9a-f]{64}", row["stream_sha256"]), "stream digest")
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
    digest = frozen_sha = frames = None
    for stage, row in rows.items():
        try:
            require(sha(Path(first.__file__)) == HELPER_SHA, "helper changed")
            for k, expected in PINS.items():
                require(sha(tools[k]) == expected, "tool changed")
            if stage == "extract":
                require(sha(tools["CLEAN_MP4"]) == SOURCE, "source changed")
            else:
                require(sha(tools["INPUT"]) == digest and sha(work / PLAN) == frozen_sha and
                        plan(digest, frames) == json.loads((work / PLAN).read_text()), "plan changed")
            launch(stage, tools, work, origin, row)
            digest = inspect(stage, tools, row, digest)
            if stage == "VTM_decode":
                require(rows["VTM_encode"]["pictures"] == row["pictures"], "VTM reports disagree")
            if stage.endswith("_decode"):
                require(row["input_stream_sha256"] == rows[stage.replace("decode", "encode")]["stream_sha256"],
                        "changed stream")
            if stage == "extract":
                frames = row["output_frame_sha256"]
                write(work / PLAN, plan(digest, frames))
                frozen_sha = sha(work / PLAN)
                print("FROZEN", frozen_sha, "RAW", digest, flush=True)
            row["status"] = "ok"
        except (ValueError, OSError, StopIteration, subprocess.SubprocessError) as exc:
            if isinstance(exc, ValueError) and str(exc) in (
                "expected two VTM pictures", "unexpected POC or type", "active reference mismatch",
                "invalid POC report", "missing lists", "foreign reference", "length mismatch",
                "first frame differs from native single-picture study", "sample mismatch",
                "frame mismatch", "wrong extraction length", "VTM reports disagree", "changed stream",
                "wrong GAL7 header", "source changed", "plan changed", "tool changed",
            ):
                row["diagnostic"] = str(exc)
            row["status"] = str(exc) if str(exc) in ("timeout", "guard_failed", "nonzero_exit") else "failed"
        print(stage, {k: v for k, v in row.items() if k != "stream_bytes"}, flush=True)
        if row["status"] != "ok":
            break
    complete = all(r["status"] == "ok" for r in rows.values())
    if not complete:
        for row in rows.values():
            row.pop("stream_bytes", None)
    write(work / RESULT, {"plan_sha256": frozen_sha, "stages": rows, "total_wall_s": round(time.monotonic()-origin, 6),
                          "status": "exact" if complete else "incomplete", "gal7_vs_vtm_pct": rate(rows) if complete else None})
    verify(work)
    write(work / "progress.json", {"finished": True, "status": "exact" if complete else "incomplete"})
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
