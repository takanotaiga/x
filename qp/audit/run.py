#!/usr/bin/env python3
"""Build one xqp header and independently audit its output, without timing."""
import argparse
from collections import Counter
from fractions import Fraction as F
import hashlib
import json
from math import isfinite
from pathlib import Path
import subprocess
import tempfile

from fixtures import DI, OK, PI, np, suite

STATUSES = (OK, PI, DI, "limit", "numerical", "profile_limit")
FLAGS = ["-std=c++20", "-O2", "-ffp-contract=off"]


def dot(a, b):
    return sum((F(x)*F(y) for x, y in zip(a, b, strict=True)), F(0))


def certificate(c, status, d):
    if not any(d):
        return False
    if status == PI:
        if any(dot(row, d) for row in c.A.T):
            return False
        cost = F(0)
        for z, l, u in zip(d, c.l, c.u, strict=True):
            if z:
                bound = u if z > 0 else l
                if not isfinite(bound):
                    return False
                cost += F(bound)*F(z)
        return cost < 0
    if any(dot(row, d) for row in c.P) or dot(c.q, d) >= 0:
        return False
    for row, l, u in zip(c.A, c.l, c.u, strict=True):
        z = dot(row, d)
        if (isfinite(l) and z < 0) or (isfinite(u) and z > 0):
            return False
    return True


def residuals(c, x, y):
    # Never subtract in floating point before converting to rational values.
    primal = stationarity = normal = F(0)
    for row, l, u, dual in zip(c.A, c.l, c.u, y, strict=True):
        z = dot(row, x)
        w = z + F(dual)
        violation = F(0)
        if isfinite(l):
            w = max(w, F(l))
            violation = max(violation, F(l)-z)
        if isfinite(u):
            w = min(w, F(u))
            violation = max(violation, z-F(u))
        scale = 1 + max(abs(z), abs(w))
        primal = max(primal, violation/scale)
        normal = max(normal, abs(z-w)/scale)
    objective = dot(c.q, x)
    for p, a, q, xi in zip(c.P, c.A.T, c.q, x, strict=True):
        px, aty = dot(p, x), dot(a, y)
        scale = 1 + max(abs(px), abs(aty), abs(F(q)))
        stationarity = max(stationarity, abs(px+aty+F(q))/scale)
        objective += F(xi)*px/2
    return (primal, stationarity, normal), objective


def oracle(c):
    if c.truth == OK:
        residual, optimum = residuals(c, c.witness, c.y)
        if not any(residual):
            return optimum
    elif certificate(c, c.truth, c.witness):
        # The zero vector also proves primal feasibility in our unbounded cases.
        if c.truth != DI or all(l <= 0 <= u for l, u in zip(c.l, c.u, strict=True)):
            return None
    raise ValueError(f"bad ground-truth witness: {c.name}")


def check(c, line, tol):
    status, *tokens = line.split()
    n, m = len(c.q), len(c.l)
    data = list(map(float, tokens))
    optimum = oracle(c)
    if status not in STATUSES or len(data) < n+m:
        raise ValueError(f"invalid driver output: {c.name}")
    out = {"case": c.name, "truth": c.truth, "status": status}
    verified = False
    error = F(0)
    if status == OK and all(map(isfinite, data)):
        res, obj = residuals(c, data[:n], data[n:n+m])
        verified = max(res) <= tol
        out.update(dict(zip(("primal", "stationarity", "normal"), map(float, res))))
        if optimum is not None:
            error = abs(obj-optimum)/(1+abs(optimum))
            out.update(objective=float(obj), optimum=float(optimum), objective_error=float(error))
    if status in (PI, DI):
        d = data[n+m:]
        verified = (len(d) == (m if status == PI else n) and all(map(isfinite, d))
                    and certificate(c, status, d))
    out["verified"] = verified
    out["accepted"] = verified and status == c.truth
    out["objective_accepted"] = out["accepted"] and error <= tol
    return out


def evaluate(driver, groups, t):
    def values(v):
        return " ".join(repr(float(x)) for x in v.flat)

    lines = []
    items = []
    for group, cases in groups.items():
        warm = group.startswith("updates_")
        for i, c in enumerate(cases):
            if not warm or i == 0:
                lines.extend([f"{len(c.q)} {len(c.l)} {len(cases) if warm else 1} {t}",
                              values(c.P), values(c.A)])
            elif not (np.array_equal(c.P, cases[0].P) and np.array_equal(c.A, cases[0].A)):
                raise ValueError("warm sequence changed coefficient matrices")
            lines.extend(map(values, (c.q, c.l, c.u)))
            items.append((group, c))
    payload = ("\n".join(lines)+"\n").encode("ascii")
    result = subprocess.run([driver], input=payload, stdout=subprocess.PIPE, check=True)
    rows = [{"group": g, "tol": t, **check(c, line, F(t))}
            for (g, c), line in zip(items, result.stdout.decode().splitlines(), strict=True)]
    return rows, hashlib.sha256(payload).hexdigest()


def counts(rows):
    by_status = Counter(r["status"] for r in rows)
    return {"cases": len(rows), "statuses": {s: by_status[s] for s in STATUSES},
            "verified_kkt": sum(r["verified"] and r["status"] == OK for r in rows),
            "verified_rays": sum(r["verified"] and r["status"] in (PI, DI) for r in rows),
            "accepted": sum(r["accepted"] for r in rows),
            "objective_accepted": sum(r["objective_accepted"] for r in rows)}


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--header", required=True, type=Path, help="standalone qp.hpp")
    ap.add_argument("--cxx", default="c++")
    ap.add_argument("--output", type=Path, help="summary JSON; default stdout")
    ap.add_argument("--details", type=Path, help="optional per-case JSON Lines")
    args = ap.parse_args()
    groups = suite()
    header = args.header.read_bytes()
    summary = {"header_sha256": hashlib.sha256(header).hexdigest(), "flags": FLAGS,
               "numpy": np.__version__, "runs": []}
    all_rows = []
    with tempfile.TemporaryDirectory() as folder:
        work = Path(folder)
        (work/"qp.hpp").write_bytes(header)
        driver = work/"audit"
        source = Path(__file__).with_name("driver.cpp")
        subprocess.run([args.cxx, *FLAGS, "-I", work, source, "-o", driver], check=True)
        for t in (1e-7, 1e-4):
            rows, digest = evaluate(driver, groups, t)
            all_rows.extend(rows)
            summary["runs"].append({
                "tolerance": t, "input_sha256": digest, "total": counts(rows),
                "groups": {g: counts([r for r in rows if r["group"] == g]) for g in groups},
                "status_mismatches": [r["group"]+"/"+r["case"] for r in rows
                                      if r["status"] in (OK, PI, DI) and r["status"] != r["truth"]],
                "objective_misses": {r["group"]+"/"+r["case"]: r["objective_error"]
                                     for r in rows if r["accepted"] and not r["objective_accepted"]},
            })
    output = json.dumps(summary, indent=2, allow_nan=False)+"\n"
    if args.output:
        args.output.write_text(output)
    else:
        print(output, end="")
    if args.details:
        args.details.write_text("".join(json.dumps(r, allow_nan=False)+"\n" for r in all_rows))
    if any(r["status"] in (OK, PI, DI) and not r["verified"] for r in all_rows):
        raise SystemExit("a reported solution or certificate failed its numerical check")


if __name__ == "__main__":
    main()
