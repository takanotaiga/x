#!/usr/bin/env python3
"""Linux-only, serial, restartable OQP benchmark. No upstream program is executed."""
import argparse
import fcntl
import gc
import json
import math
import multiprocessing as mp
import os
from pathlib import Path
import platform
import resource
import signal
import subprocess
import sys
import tempfile
import time

import streams as st

MAX_BYTES = 2*1024**3
FLAGS = ["-std=c++20", "-O3", "-Wall", "-Wextra", "-Werror", "-pedantic",
         "-ffp-contract=off", "-fPIC", "-shared"]
ADAPTERS = {
    "bridge.cpp": "b93b48c66c78664c4a3385668a5e275285ee77d7e1cd936bd8c38e30de3c1293",
    "cases.py": "9e4620952c1444c4d58d93deb4a0f20f7aa87d8cdf99dd7f357b86420d631881",
    "compare.py": "d27293627734c11f850a904e7c103ec9c870a10d86d8d4aa53708b2617666bb0",
    "public.py": "a40765b9c9671e404943579035632b51149b33f3593b68dec19d55e69e990fb7",
}


def line(obj):
    return json.dumps(obj, allow_nan=False, separators=(",", ":"))+"\n"


def number(value):
    return float(value) if math.isfinite(value) else None


def cold(backend, lib, p, a, samples):
    for sample in samples:
        result, = backend(p, a, [sample], st.TOL, lib)
        yield result


def trials(out, phase, method, lib, errors, data):
    p, a, samples, objectives, _ = data
    for iteration in range(st.REPEATS+1):
        it = (cold(method, lib, p, a, samples) if phase == "cold" else
              method(p, a, samples, st.TOL, lib))
        for k, (result, sample) in enumerate(zip(it, samples, strict=True)):
            if iteration == 0:
                continue
            status, x, y, setup, solve, wall, work = result
            check = errors(p, a, (*sample[:3], 0., objectives[k]), x, y)
            row = dict(rep=iteration, row=k+1, status=status, work=list(map(int, work)),
                       errors=[number(v) for v in check],
                       us=[number(t*1e6) for t in (setup+solve, setup, solve, wall)])
            out.write(line(row))
            out.flush()


def child(path, target, args):
    resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
    with path.open("a") as out, open(os.devnull, "w") as sink:
        os.dup2(sink.fileno(), 1)
        os.dup2(sink.fileno(), 2)
        try:
            target(out, *args)
        except Exception as exc:
            out.write(line(dict(exception=type(exc).__name__)))


def bounded(path, seconds, target, *args):
    proc = mp.get_context("fork").Process(target=child, args=(path, target, args))
    tick = time.monotonic()
    proc.start()
    try:
        proc.join(max(0., seconds-(time.monotonic()-tick)))
        if proc.is_alive():
            proc.kill()
            proc.join()
            state = "timeout"
        elif proc.exitcode < 0:
            state = "signal_"+signal.Signals(-proc.exitcode).name
        elif proc.exitcode:
            state = "child_exit_"+str(proc.exitcode)
        else:
            state = "completed"
        return state, round(time.monotonic()-tick, 6)
    finally:
        if proc.is_alive():
            proc.kill()
            proc.join()
        proc.close()


def isolation_test(work):
    def stalled(out):
        out.write(line({"kept": True}))
        out.flush()
        time.sleep(2)

    def failed(out):
        raise MemoryError

    def crashed(out):
        os._exit(29)

    p = work/"stall"
    if bounded(p, .25, stalled)[0] != "timeout" or json.loads(p.read_text()) != {"kept": True}:
        raise RuntimeError("partial log retention failed")
    p = work/"failure"
    if (bounded(p, 2, failed)[0] != "completed" or
            json.loads(p.read_text()) != {"exception": "MemoryError"} or
            bounded(work/"crash", 2, crashed)[0] != "child_exit_29"):
        raise RuntimeError("worker isolation failed")


def records(path):
    with path.open("rb") as f:
        for raw in f:
            if not raw.endswith(b"\n"):
                break  # SIGKILL may interrupt a single write.
            yield json.loads(raw)


def finish(path, name, state, wall, expected):
    data = list(records(path))
    if data and "exception" in data[-1]:
        state = data.pop()["exception"]
    if state == "completed" and len(data) != expected*st.REPEATS:
        state = "incomplete"
    return dict(group=name, status=state, wall_s=wall, trials=data)


def bench(args, meta, public, lib, shapes, loaded):
    log = args.out/"metadata.json"
    if log.exists():
        if not args.resume or json.loads(log.read_text()) != meta:
            raise ValueError("refusing restart without --resume and matching metadata")
    else:
        if any(args.out.glob("*.json*")):
            raise ValueError("missing metadata; use a new output directory")
        log.write_text(line(meta))
    for phase, name, tag, seconds in st.groups(shapes):
        key = f"{phase}/{name}/{tag}"
        base = args.out/key.replace("/", "-")
        path, done = base.with_suffix(".jsonl"), base.with_suffix(".json")
        if done.exists():
            continue
        rows = shapes[name][0]
        if path.exists():
            # Never re-run an interrupted group or discard completed rows.
            state, wall = "interrupted", None
        else:
            path.touch(exist_ok=False)
            if name not in loaded:
                state, wall = "invalid_input", None
            else:
                method = getattr(public, "run_"+tag)
                state, wall = bounded(path, seconds, trials, phase, method, lib,
                                      public.errors, loaded[name])
        evidence = finish(path, key, state, wall, rows)
        info = {k: v for k, v in evidence.items() if k != "trials"}
        info["trials_sha256"] = st.digest(path)
        tmp = done.with_suffix(".tmp")
        tmp.write_text(line(info))
        tmp.replace(done)
        print(key, evidence["status"], len(evidence["trials"]), wall, flush=True)
        gc.collect()
    # Retain every measured record, including prefixes from failed groups.
    tmp = args.out/"evidence.tmp"
    with tmp.open("w") as out:
        out.write(line(dict(meta=meta)))
        for phase, name, tag, _ in st.groups(shapes):
            base = args.out/f"{phase}-{name}-{tag}"
            info = json.loads(base.with_suffix(".json").read_text())
            path = base.with_suffix(".jsonl")
            if st.digest(path) != info["trials_sha256"]:
                raise ValueError("checkpoint drift")
            record = finish(path, info["group"], info["status"], info["wall_s"], shapes[name][0])
            out.write(line(record))
    tmp.replace(args.out/"evidence.jsonl")


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--cpu", type=int, required=True)
    ap.add_argument("--out", type=Path, required=True)
    ap.add_argument("--qp-dir", type=Path, default=st.HERE.parent)
    ap.add_argument("--header", type=Path, default=st.HERE.parent/"qp.hpp")
    ap.add_argument("--cxx", default="g++")
    ap.add_argument("--resume", action="store_true")
    source = ap.add_mutually_exclusive_group(required=True)
    source.add_argument("--synthetic", action="store_true")
    source.add_argument("--data", type=Path, help="external numeric files under oqp/<sequence>/")
    args = ap.parse_args()
    os.sched_setaffinity(0, {args.cpu})
    for k in ("OPENBLAS_NUM_THREADS", "OMP_NUM_THREADS", "MKL_NUM_THREADS", "NUMEXPR_NUM_THREADS"):
        os.environ[k] = "1"
    if st.digest(args.header) != st.HEADER:
        ap.error("wrong header")
    st.manifest()
    for name, expected in ADAPTERS.items():
        if st.digest(args.qp_dir/name) != expected:
            ap.error(f"wrong adapter {name}")
    args.out.mkdir(exist_ok=True, parents=True)
    sys.path.insert(0, str(args.qp_dir.resolve()))
    import public
    import numpy, scipy, osqp, piqp, proxsuite
    packages = dict(numpy=numpy.__version__, scipy=scipy.__version__, osqp=osqp.__version__,
                    piqp=piqp.__version__, proxsuite=proxsuite.__version__)
    if (packages["osqp"], packages["piqp"], packages["proxsuite"]) != ("1.1.3", "0.8.1", "0.8.4"):
        ap.error("wrong solver packages")
    shapes = st.TOY if args.synthetic else st.SHAPES
    with (args.out/"lock").open("a") as lock, tempfile.TemporaryDirectory() as tmp:
        fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        work = Path(tmp)
        (work/"qp.hpp").write_bytes(args.header.read_bytes())
        (work/"bridge.cpp").write_bytes((args.qp_dir/"bridge.cpp").read_bytes())
        subprocess.run([args.cxx, *FLAGS, "bridge.cpp", "-o", "bridge.so"], check=True, cwd=work)
        lib = public.bridge(work/"bridge.so")
        cpu = next((s.partition(":")[2].strip() for s in Path("/proc/cpuinfo").read_text().splitlines()
                    if s.startswith("model name")), platform.machine())
        meta = dict(synthetic=args.synthetic, cpu=args.cpu, cpu_name=cpu,
                    platform=platform.machine(), python=platform.python_version(), flags=FLAGS,
                    compiler=subprocess.check_output([args.cxx, "--version"], text=True).splitlines()[0],
                    packages=packages, header=st.digest(work/"qp.hpp"), adapters=ADAPTERS,
                    bridge=st.digest(work/"bridge.so"), runner=st.digest(__file__),
                    loader=st.digest(st.__file__), plan=st.PLAN, manifest=st.MANIFEST,
                    revision=st.REVISION, memory=MAX_BYTES, tolerance=st.TOL, gate=st.GATE,
                    repeats=st.REPEATS, streams={})
        resource.setrlimit(resource.RLIMIT_AS, (MAX_BYTES, MAX_BYTES))
        if args.synthetic:
            isolation_test(work)
        loaded = {}
        for name, shape in shapes.items():
            try:
                data = st.read(args.data, name, shape, args.synthetic)
                meta["streams"][name] = data[-1]
                loaded[name] = data
            except (ValueError, OSError, KeyError) as exc:
                if args.synthetic:
                    raise
                meta["streams"][name] = dict(input_error=type(exc).__name__)
        bench(args, meta, public, lib, shapes, loaded)


if __name__ == "__main__":
    main()
