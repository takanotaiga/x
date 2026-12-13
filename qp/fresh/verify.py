#!/usr/bin/env python3
"""Validate sparse conversion and source point data without importing any QP solver."""
import argparse
import json
import os
from pathlib import Path
import resource
import subprocess
import sys

import qplib_io as q


def prepare(root, row):
    name = row["id"]
    with q.input_file(root, name, "qplib").open() as f:
        problem = q.Problem(f, row)
    arrays = problem.arrays()
    try:
        with q.input_file(root, name, "sol").open() as f:
            reference, upper = problem.reference(f)
    except (OSError, ValueError, ArithmeticError) as exc:
        reference, upper = dict(source="unavailable", error=type(exc).__name__), None
    return problem, arrays, reference, upper


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("root", type=Path)
    ap.add_argument("--cpu", required=True, type=int)
    ap.add_argument("--worker", type=int, help=argparse.SUPPRESS)
    args = ap.parse_args()
    os.sched_setaffinity(0, {args.cpu})
    for k in ("OPENBLAS_NUM_THREADS", "MKL_NUM_THREADS", "OMP_NUM_THREADS", "NUMEXPR_NUM_THREADS"):
        os.environ[k] = "1"
    rows = q.inventory()
    if args.worker is not None:
        resource.setrlimit(resource.RLIMIT_AS, (2*1024**3, 2*1024**3))
        row = rows[args.worker]
        p, (h, a, _), ref, upper = prepare(args.root, row)
        info = dict(name=row["id"], n=p.n, m=p.m, matrix_rows=a.shape[0], p_nnz=h.nnz,
                    a_nnz=a.nnz, reference=ref, usable_upper=upper is not None)
        print(json.dumps(info, allow_nan=False))
        return
    for i, row in enumerate(rows):
        cmd = [sys.executable, "-B", __file__, str(args.root), "--cpu", str(args.cpu), "--worker", str(i)]
        try:
            proc = subprocess.run(cmd, stdout=subprocess.PIPE, text=True, timeout=60)
            info = (json.loads(proc.stdout) if proc.returncode == 0 else
                    dict(name=row["id"], failure="load_error"))
        except subprocess.TimeoutExpired:
            info = dict(name=row["id"], failure="load_timeout")
        print(json.dumps(info, allow_nan=False), flush=True)


if __name__ == "__main__":
    main()
