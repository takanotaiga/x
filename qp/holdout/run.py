#!/usr/bin/env python3
"""Bounded Linux driver. One fresh isolated process per solver/problem group."""
import argparse
import csv
import gc
import hashlib
import io
import json
import math
import multiprocessing as mp
import os
from pathlib import Path
import platform
import resource
import signal
from statistics import median
import subprocess
import sys
import tempfile
import time

from plan import SOLVERS, inventory

COLUMNS = ("case,n,m,solver,status,passed,total,native_us,setup_us,solve_us,"
           "binding_us,primal,dual,normal,gap,objective,work").split(",")
TOL, GATE, REPEATS = 1e-7, 1e-6, 3
MAX_BYTES = 2 * 1024**3
FLAGS = ["-std=c++20", "-O3", "-Wall", "-Wextra", "-Werror", "-pedantic",
         "-ffp-contract=off", "-fPIC", "-shared"]


def digest(path):
    with open(path, "rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def structure(p, a):
    # Symbolic full-row skyline only. No active set, Hessian update,
    # ordering changes or actual factor performance are inferred from it.
    import numpy as np
    import scipy.sparse as sp
    m, n = a.shape
    def edge(B, start):
        nonempty = np.diff(B.indptr) != 0
        out = np.zeros(B.shape[0], dtype=np.int64)
        ptr = B.indptr[:-1] if start else B.indptr[1:] - 1
        out[nonempty] = B.indices[ptr[nonempty]]
        return out
    last = edge(a, False)
    before = np.cumsum(np.bincount(last, minlength=n), dtype=np.int64)
    xs = np.arange(n) + np.r_[0, before[:-1]]
    ys = np.empty(m, dtype=np.int64)
    order = np.argsort(last, kind="stable")
    ys[order] = last[order] + 1 + np.arange(m)
    first = np.where(np.diff(p.indptr), np.minimum(edge(p, True), np.arange(n)), np.arange(n))
    slots = int(np.sum(xs+1-xs[first]) + np.sum(np.where(np.diff(a.indptr),
                                                        ys+1-xs[edge(a, True)], 1)))
    return dict(n=n, m=m, a_nnz=a.nnz, p_lower_nnz=sp.tril(p).nnz,
                kkt_lower_nnz=n+m+a.nnz+sp.tril(p, k=-1).nnz, skyline_doubles=slots)


def finite(value):
    return float(value) if math.isfinite(value) else None


def trials(backend, lib, p, a, data, errors):
    measured = []
    for step in range(-1, REPEATS):
        result, = backend(p, a, [data], TOL, lib)
        status, x, y, setup, solve, wall, work = result
        if step == -1:
            continue
        checks = [finite(v) for v in errors(p, a, data, x, y)]
        measured.append(dict(status=status, errors=checks, work=list(map(int, work)),
                             us=[finite(v*1e6) for v in (setup+solve, setup, solve, wall)]))
    return measured


def child(tx, func, args):
    try:
        # Keep native libraries' output out of the CSV and disable core dumps.
        resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
        with open(os.devnull, "w") as sink:
            os.dup2(sink.fileno(), 1)
            os.dup2(sink.fileno(), 2)
        rows = func(*args)
        tx.send(("completed", rows))
    except Exception as exc:
        tx.send((type(exc).__name__, []))
    finally:
        tx.close()


def bounded(seconds, func, *args):
    ctx = mp.get_context("fork")
    rx, tx = ctx.Pipe(duplex=False)
    proc = ctx.Process(target=child, args=(tx, func, args))
    start = time.monotonic()
    proc.start()
    tx.close()
    try:
        # The child sends only three tiny timing/error records, never x or y.
        status, rows = "no_output", []
        if rx.poll(max(0, seconds - (time.monotonic()-start))):
            try:
                status, rows = rx.recv()
            except EOFError:
                pass
        proc.join(max(0, seconds - (time.monotonic()-start)))
        if proc.is_alive():
            proc.kill()
            proc.join()
            status, rows = "timeout", []
        elif proc.exitcode < 0:
            status, rows = "signal_" + signal.Signals(-proc.exitcode).name, []
        elif proc.exitcode:
            status, rows = "child_exit_" + str(proc.exitcode), []
        return status, rows, round(time.monotonic()-start, 6)
    finally:
        rx.close()
        if proc.is_alive():
            proc.kill()
            proc.join()
        proc.close()


def aggregate(case, solver, shape, state, rows):
    result = dict.fromkeys(COLUMNS, "")
    result.update(case=case["case"], n=case["n"], m=shape.get("m", ""), solver=solver,
                  status=state, passed=0, total=REPEATS)
    if state != "completed":
        return result
    if len(rows) != REPEATS:
        raise ValueError("incomplete solver group")
    result["status"] = "|".join(sorted({r["status"] for r in rows}))
    result["passed"] = sum(r["status"] == "solved" and
                           all(x is not None and 0 <= x <= GATE for x in r["errors"]) for r in rows)
    result["work"] = ":".join(map(str, rows[0]["work"]))
    for k, vals in zip(COLUMNS[7:11], zip(*(r["us"] for r in rows)), strict=True):
        if None not in vals and min(vals) >= 0:
            result[k] = median(vals)
    for k, vals in zip(COLUMNS[11:16], zip(*(r["errors"] for r in rows)), strict=True):
        if None not in vals:
            result[k] = max(vals)
    return result


def synthetic():
    import numpy as np
    from scipy import sparse
    p = sparse.eye(2, format="csr")
    a = sparse.csr_matrix([[1., 1.], [1., 0.], [0., 1.]])
    data = (np.zeros(2), np.array([1., 0., 0.]), np.ones(3), 5., 5.25)
    if structure(p, a)["skyline_doubles"] != 11:
        raise ValueError("symbolic profile mismatch")
    return p, a, data


def test_limits():
    def exhausted():
        raise MemoryError
    def crashed():
        os._exit(29)
    for wait, func, args, expected in ((.05, time.sleep, (1,), "timeout"),
                                       (2, exhausted, (), "MemoryError"),
                                       (2, crashed, (), "child_exit_29")):
        if bounded(wait, func, *args)[0] != expected:
            raise RuntimeError("isolation self-test failed")


def matrix(public, args, case):
    if args.stage == "synthetic":
        return synthetic()
    # public.load checks the name before opening a MATLAB member. Decode
    # one case in the parent, outside all solver timers and child budgets.
    row, = public.load(args.archive, args.objectives, case["n"], [case["case"]])
    name, p, a, data = row
    if name != case["case"] or p.shape != (case["n"], case["n"]):
        raise ValueError("dimension mismatch against frozen metadata")
    return p, a, data


def measure(args, public, lib, planned, meta):
    methods = dict(xqp=public.run_xqp, osqp=public.run_osqp,
                   piqp=public.run_piqp, proxqp=public.run_proxqp)
    with args.output.open("x", newline="") as f, args.raw.open("x") as raw:
        raw.write(json.dumps({"meta": meta})+"\n")
        out = csv.DictWriter(f, COLUMNS, lineterminator="\n")
        out.writeheader()
        for i, case in enumerate(planned):
            if case["stage"] != args.stage:
                continue
            shape = {}
            load_error = None
            try:
                p, a, data = matrix(public, args, case)
                shape = structure(p, a)
            except Exception as exc:
                load_error = "load_" + type(exc).__name__
            j = i % len(SOLVERS)
            for solver in SOLVERS[j:] + SOLVERS[:j]:
                state, rows, wall = load_error, [], None
                if not load_error:
                    state, rows, wall = bounded(case["seconds"], trials, methods[solver],
                                                lib, p, a, data, public.errors)
                record = aggregate(case, solver, shape, state, rows)
                evidence = dict(case=case["case"], solver=solver, structure=shape,
                                group_status=state, wall_s=wall, trials=rows)
                raw.write(json.dumps(evidence, allow_nan=False)+"\n")
                raw.flush()
                out.writerow(record)
                f.flush()
                if args.stage == "synthetic" and record["passed"] != REPEATS:
                    raise RuntimeError(f"synthetic check failed: {record}")
            if not load_error:
                del p, a, data
            gc.collect()


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--qp-dir", type=Path, default=Path(__file__).resolve().parents[1])
    ap.add_argument("--header", type=Path, required=True)
    ap.add_argument("--sha256", required=True, help="precommitted header digest")
    ap.add_argument("--cxx", default="g++")
    ap.add_argument("--cpu", type=int, required=True)
    ap.add_argument("--stage", choices=["synthetic", "smoke", "rest"], required=True)
    ap.add_argument("--archive", type=Path)
    ap.add_argument("--objectives", type=Path)
    ap.add_argument("--output", type=Path, required=True)
    ap.add_argument("--raw", type=Path, required=True)
    args = ap.parse_args()
    if args.output.exists() or args.raw.exists() or args.output.resolve() == args.raw.resolve():
        ap.error("use two distinct, unused output paths")
    header = args.header.read_bytes()
    if hashlib.sha256(header).hexdigest() != args.sha256:
        ap.error("solver header does not match the frozen revision")
    if args.stage == "synthetic":
        planned = [dict(case="synthetic", n=2, seconds=4, stage="synthetic")]
    else:
        if not args.archive or not args.objectives:
            ap.error("need --archive and --objectives")
        planned = inventory(args.archive, args.objectives)
        manifest = Path(__file__).with_name("inventory.csv")
        with manifest.open() as f:
            expected = list(csv.DictReader(f))
        if [{k: str(v) for k, v in r.items()} for r in planned] != expected:
            ap.error("inventory changed")
    os.sched_setaffinity(0, {args.cpu})
    for key in ("OPENBLAS_NUM_THREADS", "OMP_NUM_THREADS", "MKL_NUM_THREADS", "NUMEXPR_NUM_THREADS"):
        os.environ[key] = "1"
    sys.path.insert(0, str(args.qp_dir.resolve()))
    import public
    import numpy, scipy, osqp, piqp, proxsuite
    with tempfile.TemporaryDirectory() as temp:
        work = Path(temp)
        (work/"qp.hpp").write_bytes(header)
        (work/"bridge.cpp").write_bytes((args.qp_dir/"bridge.cpp").read_bytes())
        subprocess.run([args.cxx, *FLAGS, "bridge.cpp", "-o", "bridge.so"], cwd=work, check=True)
        lib = public.bridge(work/"bridge.so")
        resource.setrlimit(resource.RLIMIT_AS, (MAX_BYTES, MAX_BYTES))
        meta = dict(stage=args.stage, cpu=args.cpu, machine=platform.machine(),
                    python=platform.python_version(), flags=FLAGS, header_sha256=args.sha256,
                    bridge_sha256=digest(work/"bridge.so"), limit_bytes=MAX_BYTES,
                    compile_version=subprocess.check_output([args.cxx, "--version"], text=True).splitlines()[0],
                    tol=TOL, gate=GATE, repeats=REPEATS,
                    hashes={k: digest(args.qp_dir/k) for k in ("public.py", "compare.py", "bridge.cpp")},
                    harness_sha256=digest(__file__),
                    packages={m.__name__: m.__version__ for m in (numpy, scipy, osqp, piqp, proxsuite)})
        if args.stage == "synthetic":
            test_limits()
        else:
            meta.update(archive_sha256=digest(args.archive), objectives_sha256=digest(args.objectives),
                        inventory_sha256=digest(manifest))
        measure(args, public, lib, planned, meta)


if __name__ == "__main__":
    main()
