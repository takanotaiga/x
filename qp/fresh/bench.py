#!/usr/bin/env python3
"""Isolated QPLIB v9 runner. A real run explicitly requires --data and --sha256."""
import argparse
from decimal import Decimal as D, Inexact, localcontext
import fcntl
from hashlib import sha256
import json
import math
import mmap
import multiprocessing as mp
import os
from pathlib import Path
import platform
import resource
import subprocess
import sys
import tempfile
import time

import qplib_io as q
import synthetic
import verify

sys.path.insert(0, str(q.HERE.parent/"holdout"))
import run as isolation

SOLVERS = ("xqp", "osqp", "piqp", "proxqp")
LOAD_CAP, SOLVE_CAP, MEMORY = 60, 15, 2*1024**3
TOL, GATE, REPEATS = 1e-7, 1e-6, 3
REFERENCES = "150acb6e59ae8b12fa510f956f91fe3045de0067a33319056a5f174dc6a9eccd"
ADAPTERS = {
    "bridge.cpp": "b93b48c66c78664c4a3385668a5e275285ee77d7e1cd936bd8c38e30de3c1293",
    "cases.py": "9e4620952c1444c4d58d93deb4a0f20f7aa87d8cdf99dd7f357b86420d631881",
    "compare.py": "d27293627734c11f850a904e7c103ec9c870a10d86d8d4aa53708b2617666bb0",
    "public.py": "a40765b9c9671e404943579035632b51149b33f3593b68dec19d55e69e990fb7",
}
FIXTURES = ("CCB", "CCL", "DCL")


def line(obj):
    return json.dumps(obj, allow_nan=False, separators=(",", ":"))+"\n"


def repeated(backend, lib, errors, p, a, data, upper, buffer):
    """Three fresh measured solves after a discarded cold call."""
    import numpy as np
    n, m = p.shape[0], a.shape[0]
    vectors = np.frombuffer(buffer, dtype=np.float64).reshape(REPEATS, n+m)
    trials = []
    for rep in range(-1, REPEATS):
        r, = backend(p, a, [data], TOL, lib)
        status, x, y, setup, solve, elapsed, work = r
        if rep < 0:
            continue
        checks = [isolation.finite(v) for v in errors(p, a, data, x, y)[:4]]
        f = isolation.finite(x@(.5*(p@x)+data[0])+data[3])
        excess = (max(0., f-upper)/(1+abs(upper))
                  if upper is not None and f is not None else None)
        vectors[rep, :n] = x
        vectors[rep, n:] = y
        trials.append(dict(status=status, work=list(map(int, work)), errors=checks,
                           objective=f, excess=excess, us=[isolation.finite(v*1e6)
                           for v in (setup+solve, setup, solve, elapsed)]))
    return trials


def enclosure(p, vector, verified_upper):
    """Re-evaluate with exact source coefficients, exact binary64 vectors."""
    x = [D.from_float(float(v)) for v in vector[:p.n]]
    y = [D.from_float(float(v)) for v in vector[p.n:]]
    obj, violation, lower = p.check(x, y)
    upper = verified_upper
    if not violation and (upper is None or obj < upper):
        upper = obj
    width = None
    meets_gate = False
    inconsistent = False
    if upper is not None and lower is not None:
        with localcontext() as ctx:
            ctx.prec = 5000
            ctx.traps[Inexact] = True
            delta = upper-lower
            scale = 1+max(abs(upper), abs(lower))
            inconsistent = delta < 0
            meets_gate = not inconsistent and delta <= D("1e-6")*scale
            ctx.traps[Inexact] = False
            ctx.prec = 60
            width = float(delta/scale)
    return dict(exact_primal=not violation, max_violation=str(violation),
                exact_objective=str(obj), lower=None if lower is None else str(lower),
                upper=None if upper is None else str(upper), normalized_width=width,
                inconsistent=inconsistent, width_le_gate=meets_gate)


def certificates(p, buffer, trials, upper):
    import numpy as np
    vectors = np.frombuffer(buffer, dtype=np.float64).reshape(REPEATS, -1)
    audits = {}
    for rep, trial in enumerate(trials):
        v = vectors[rep]
        if trial["status"] != "solved" or not np.isfinite(v).all():
            continue
        key = sha256(v.astype("<f8", copy=False).tobytes()).hexdigest()
        trial["vector_sha256"] = key
        if key not in audits:
            try:
                audits[key] = enclosure(p, v, upper)
            except ArithmeticError as exc:
                audits[key] = dict(error=type(exc).__name__)
    return audits


def worker(tx, root, row, index, public, lib):
    try:
        if root is None:
            p, ref, upper = synthetic.toy(row["type"], row["type"] != "DCL")
            arrays = p.arrays()
        else:
            p, arrays, ref, upper = verify.prepare(root, row)
        h, a, data = arrays
        info = dict(name=row["id"], n=p.n, m=p.m, matrix_rows=a.shape[0],
                    p_nnz=h.nnz, a_nnz=a.nnz, reference=ref, usable_upper=upper is not None)
        if root is not None:
            frozen = json.loads((q.HERE/"references.jsonl").read_text().splitlines()[index])
            if info != frozen:
                raise ValueError("reference or structure changed")
    except Exception as exc:
        tx.send(("load_"+type(exc).__name__, {}))
        tx.close()
        return
    tx.send(("loaded", info))
    offset = index % len(SOLVERS)
    for tag in SOLVERS[offset:]+SOLVERS[:offset]:
        try:
            method = getattr(public, "run_"+tag)
            size = 8*REPEATS*(p.n+a.shape[0])
            with mmap.mmap(-1, size) as buffer:
                state, trials, elapsed = isolation.bounded(
                    SOLVE_CAP, repeated, method, lib, public.errors, h, a, data,
                    None if upper is None else float(upper), buffer)
                # This additional exact audit runs after the capped native group.
                audit = certificates(p, buffer, trials, upper) if state == "completed" else {}
            result = dict(solver=tag, state=state, group_s=elapsed, trials=trials, audits=audit)
        except Exception as exc:
            result = failure(tag, type(exc).__name__)
        tx.send(result)
    tx.close()


def failure(tag, state):
    return dict(solver=tag, state=state, group_s=None, trials=[], audits={})


def one(root, row, i, public, lib, journal):
    ctx = mp.get_context("fork")
    rx, tx = ctx.Pipe(duplex=False)
    proc = ctx.Process(target=worker, args=(tx, root, row, i, public, lib))
    start = time.monotonic()
    proc.start()
    tx.close()
    name = row["id"]
    info, results = {}, []
    try:
        if not rx.poll(max(0., LOAD_CAP-(time.monotonic()-start))):
            proc.kill()
            state = "load_timeout"
        else:
            try:
                state, info = rx.recv()
            except EOFError:
                state = "loader_exit"
        elapsed = round(time.monotonic()-start, 6)
        journal.write(line(dict(name=name, state=state, load_s=elapsed, info=info)))
        journal.flush()
        if state == "loaded":
            for _ in SOLVERS:
                try:
                    result = rx.recv()
                except EOFError:
                    break
                results.append(result)
                journal.write(line(result))
                journal.flush()
                print(name, result["solver"], result["state"], result["group_s"], flush=True)
        proc.join()
        exitcode = proc.exitcode
    finally:
        rx.close()
        if proc.is_alive():
            proc.kill()
            proc.join()
        proc.close()
    names = {r["solver"] for r in results}
    missing = state if state != "loaded" else "process_exit_"+str(exitcode)
    for tag in SOLVERS:
        if tag not in names:
            results.append(failure(tag, missing))
    return dict(name=name, state=state, exitcode=exitcode, load_s=elapsed, info=info, groups=results)


def campaign(args, public, lib, meta):
    rows = ([dict(id="toy_"+kind, type=kind) for kind in FIXTURES]
            if args.synthetic else q.inventory())
    out = args.out
    record = out/"metadata.json"
    if record.exists():
        if not args.resume or json.loads(record.read_text()) != meta:
            raise ValueError("refusing mismatched or unrequested restart")
    else:
        if any(out.glob("*.json*")):
            raise ValueError("output directory lacks metadata")
        record.write_text(line(meta))
    for i, row in enumerate(rows):
        done = out/(row["id"]+".json")
        log = out/(row["id"]+".jsonl")
        if done.exists():
            continue
        if log.exists():
            # Do not retry a started case. Keep the already-finished groups.
            parts = [json.loads(r) for r in log.read_bytes().splitlines(keepends=True)
                     if r.endswith(b"\n")]
            start = parts[0] if parts else dict(name=row["id"], load_s=None, info={})
            groups = parts[1:]
            present = {r["solver"] for r in groups}
            groups += [failure(k, "interrupted") for k in SOLVERS if k not in present]
            result = dict(start, state="interrupted", exitcode=None, groups=groups)
        else:
            with log.open("x") as j:
                result = one(args.data, row, i, public, lib, j)
        tmp = done.with_suffix(".tmp")
        tmp.write_text(line(result))
        tmp.replace(done)
        if args.synthetic:
            validate_synthetic(result)
    with (out/"evidence.tmp").open("w") as f:
        f.write(line(dict(meta=meta)))
        for row in rows:
            f.write((out/(row["id"]+".json")).read_text())
    (out/"evidence.tmp").replace(out/"evidence.jsonl")


def validate_synthetic(case):
    if case["state"] != "loaded":
        raise ValueError("synthetic loader failed")
    for group in case["groups"]:
        if group["state"] != "completed" or len(group["trials"]) != REPEATS:
            raise ValueError("synthetic solver not completed")
        for r in group["trials"]:
            if (r["status"] != "solved" or max(r["errors"]) > GATE or
                    r["excess"] != (0. if case["info"]["usable_upper"] else None) or
                    not group["audits"][r["vector_sha256"]]["width_le_gate"]):
                raise ValueError("synthetic checks failed")


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    source = ap.add_mutually_exclusive_group(required=True)
    source.add_argument("--data", type=Path)
    source.add_argument("--synthetic", action="store_true")
    ap.add_argument("--cpu", type=int, required=True)
    ap.add_argument("--header", type=Path, default=q.HERE.parent/"qp.hpp")
    ap.add_argument("--qp-dir", type=Path, default=q.HERE.parent)
    ap.add_argument("--sha256", required=True)
    ap.add_argument("--out", type=Path, required=True)
    ap.add_argument("--cxx", default="g++")
    ap.add_argument("--resume", action="store_true")
    args = ap.parse_args()
    os.sched_setaffinity(0, {args.cpu})
    for key in ("OMP_NUM_THREADS", "OPENBLAS_NUM_THREADS", "MKL_NUM_THREADS", "NUMEXPR_NUM_THREADS"):
        os.environ[key] = "1"
    if args.sha256 != q.HEADER or q.digest(args.header) != q.HEADER:
        ap.error("only the frozen v9 revision is admitted")
    q.manifest()
    if q.digest(q.HERE/"references.jsonl") != REFERENCES:
        ap.error("unrecognized reference validation")
    for path, expected in ADAPTERS.items():
        if q.digest(args.qp_dir/path) != expected:
            ap.error("unexpected adapter "+path)
    isolation_hash = q.digest(isolation.__file__)
    if isolation_hash != "a04438e86d5841729d63a86653801fddc497f6eeb59ade968f64774e5a6b63f9":
        ap.error("unexpected isolation helper")
    sys.path.insert(0, str(args.qp_dir.resolve()))
    import public
    import numpy, scipy, osqp, piqp, proxsuite
    versions = dict(numpy=numpy.__version__, scipy=scipy.__version__, osqp=osqp.__version__,
                    piqp=piqp.__version__, proxsuite=proxsuite.__version__)
    if (versions["osqp"], versions["piqp"], versions["proxsuite"]) != ("1.1.3", "0.8.1", "0.8.4"):
        ap.error("wrong control versions")
    args.out.mkdir(exist_ok=True, parents=True)
    with (args.out/"lock").open("a") as lock, tempfile.TemporaryDirectory() as tmp:
        fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        work = Path(tmp)
        (work/"qp.hpp").write_bytes(args.header.read_bytes())
        (work/"bridge.cpp").write_bytes((args.qp_dir/"bridge.cpp").read_bytes())
        subprocess.run([args.cxx, *isolation.FLAGS, "bridge.cpp", "-o", "bridge.so"], cwd=work, check=True)
        lib = public.bridge(work/"bridge.so")
        meta = dict(synthetic=args.synthetic, cpu=args.cpu, platform=platform.machine(),
                    python=platform.python_version(), versions=versions,
                    compiler=subprocess.check_output([args.cxx, "--version"], text=True).splitlines()[0],
                    flags=isolation.FLAGS, header=q.digest(work/"qp.hpp"), bridge=q.digest(work/"bridge.so"),
                    adapters=ADAPTERS, isolation=isolation_hash, references=REFERENCES,
                    files={k: q.digest(q.HERE/k) for k in ("bench.py", "verify.py", "qplib_io.py",
                           "synthetic.py", "PLAN.md", "qplib.csv", "inputs.csv")},
                    load_cap=LOAD_CAP, group_cap=SOLVE_CAP, memory=MEMORY, repeats=REPEATS,
                    tolerance=TOL, gate=GATE)
        resource.setrlimit(resource.RLIMIT_AS, (MEMORY, MEMORY))
        if args.synthetic:
            isolation.test_limits()
        campaign(args, public, lib, meta)


if __name__ == "__main__":
    main()
