#!/usr/bin/env python3
"""Paired, untimed checks for stock xqp. No non-standard Python imports."""
import argparse
import csv
import hashlib
import json
import math
from fractions import Fraction as F
from pathlib import Path
import subprocess
import sys
import tempfile
from typing import NamedTuple

ROOT = Path(__file__).resolve().parent
SOL, PI, DI = "solved", "primal_infeasible", "dual_infeasible"
VIEWS = ("identity", "variables", "rows", "cost_up", "cost_down", "shuffle", "combined")
FLAGS = ["-std=c++20", "-O2", "-ffp-contract=off"]


class QP(NamedTuple):
    P: list
    A: list
    q: list
    lo: list  # None = absent lower endpoint
    hi: list  # None = absent upper endpoint


def require(condition, message):
    if not condition:
        raise ValueError(message)


def dot(a, b):
    return sum((x*y for x, y in zip(a, b, strict=True)), F(0))


def gram(B):
    columns = list(zip(*B, strict=True))
    return [[dot(i, j) for j in columns] for i in columns]


def eye(n):
    return [[int(i == j) for j in range(n)] for i in range(n)]


def planted(B, A, x, y, lo, hi):
    P = gram(B)
    q = [-dot(p, x)-dot(a, y) for p, a in zip(P, zip(*A, strict=True), strict=True)]
    return QP(P, A, q, lo, hi), SOL, x, y


def cases():
    # Identity rows guarantee positive definiteness, independently of the extras.
    yield "mixed", planted(
        eye(5)+[[1, 2, 0, 1, 0], [0, 1, -1, 1, 2]],
        [[1, 1, 0, 0, 1], [1, -1, 1, 0, 0], [0, 0, 1, -1, 0],
         [0, 1, 0, 1, 0], [1, 0, 1, 0, -1], [0, 1, 1, 1, 0]],
        [1, F(-1, 2), F(1, 4), 0, -1], [F(1, 2), F(-3, 4), F(1, 4), 0, 0, 0],
        [F(-1, 2), F(7, 4), None, -1, 0, None], [F(-1, 2), None, F(1, 4), 1, 3, None])
    # Six equalities in five variables. The last equality is dependent.
    b = [1, -2, 3, 1, 0, 2]
    yield "equalities", planted(
        eye(5)+[[1, 2, -1, 1, 1]],
        [[1, -1, 0, 0, 0], [0, 1, -1, 0, 0], [0, 0, 1, -1, 0],
         [0, 0, 0, 1, -1], [1, 1, 1, 1, 1], [1, 0, 0, -1, 0], [0, 1, 0, 0, 1]],
        [1, 0, 2, -1, -2], [1, -1, 2, -2, F(1, 2), 0, 0], b+[-3], b+[None])
    # Bounded but nonunique: a simultaneous translation of x0 and x1 is free.
    yield "flat", planted([[1, -1, 0], [0, 0, 1]], eye(3),
                          [1, 0, 1], [0, 0, 1], [-2]*3, [2, 2, 1])
    # Public 32-variable objective counterexample. No experimental solver code.
    B = [[int(j == k)-int(j == k+1) for j in range(32)] for k in range(0, 32, 2)]
    yield "wide", planted(B, eye(32), [2**14]*32, [F(2)**-30]*32, [-2**14]*32, [2**14]*32)
    A = [[1, -1, 0], [0, 1, -1], [-1, 0, 1]]
    yield "cycle", (QP(eye(3), A, [0]*3, [0, 0, 1], [0, 0, 1]), PI, [-1]*3, [])
    yield "recession", (QP(gram([[1, 0, 0], [0, 0, 1]]),
                           eye(3)+[[0, -2, 0]], [1, -1, 0],
                           [-1, 0, 0, None], [1, None, 0, 1]), DI, [0, 1, 0], [])


def digest(data):
    return hashlib.sha256(data).hexdigest()


def view(g, name):
    def axes(n, tag, exponents):
        order = list(range(n))
        if name in ("shuffle", "combined"):
            order.sort(key=lambda i: digest(f"xqp-1:{tag}:{i}".encode()))
            require(order != list(range(n)), "trivial permutation")
        return [(i, F(2)**(exponents[i % 4] if name in (tag, "combined") else 0))
                for i in order]
    return (axes(len(g.q), "variables", (-5, 4, -2, 3)),
            axes(len(g.A), "rows", (3, -4, 2, -2)),
            F(2)**{"cost_up": 12, "cost_down": -12, "combined": -12}.get(name, 0))


def invert(axis):
    return [(k, s) for _, k, s in sorted((i, k, F(1)/s) for k, (i, s) in enumerate(axis))]


def transform(g, V, R, c):
    def bounds(b):
        return [None if b[i] is None else r*b[i] for i, r in R]
    return QP([[c*t*g.P[i][j]*s for j, s in V] for i, t in V],
              [[r*g.A[i][j]*s for j, s in V] for i, r in R],
              [c*s*g.q[j] for j, s in V], bounds(g.lo), bounds(g.hi))


def back(axis, v, c=F(1)):
    out = [None]*len(axis)
    for (i, s), z in zip(axis, v, strict=True):
        out[i] = s*z/c
    return out


def ray(g, status, d):
    if not any(d):
        return False
    if status == PI:
        cost = F(0)
        for z, l, u in zip(d, g.lo, g.hi, strict=True):
            if z:
                b = u if z > 0 else l
                if b is None:
                    return False
                cost += z*b
        return cost < 0 and not any(dot(a, d) for a in zip(*g.A, strict=True))
    if status != DI or dot(g.q, d) >= 0 or any(dot(p, d) for p in g.P):
        return False
    for a, l, u in zip(g.A, g.lo, g.hi, strict=True):
        z = dot(a, d)
        if (l is not None and z < 0) or (u is not None and z > 0):
            return False
    return True


def metrics(g, x, y):
    primal = normal = station = F(0)
    for a, l, u, dual in zip(g.A, g.lo, g.hi, y, strict=True):
        def clip(t):
            if l is not None:
                t = max(l, t)
            return t if u is None else min(u, t)
        z = dot(a, x)
        w = clip(z+dual)
        scale = 1+max(abs(z), abs(w))
        primal = max(primal, abs(z-clip(z))/scale)
        normal = max(normal, abs(z-w)/scale)
    obj = dot(g.q, x)
    for p, a, q, xi in zip(g.P, zip(*g.A, strict=True), g.q, x, strict=True):
        px, aty = dot(p, x), dot(a, y)
        station = max(station, abs(px+aty+q)/(1+max(abs(px), abs(aty), abs(q))))
        obj += px*xi/2
    return (primal, station, normal), obj


def known(g, truth, x, y):
    if truth == SOL:
        res, f = metrics(g, x, y)
        require(not any(res), "nonzero planted KKT")
        return f
    require(ray(g, truth, x), "bad planted ray")
    if truth == DI:
        require(all((l is None or l <= 0) and (u is None or u >= 0)
                    for l, u in zip(g.lo, g.hi, strict=True)), "origin not feasible")
    return None


def wire(g, tol):
    def encode(v):
        d = float(v)
        require(math.isfinite(d) and (not v or abs(d) >= sys.float_info.min)
                and F(d) == v, "unsafe coefficient")
        return d.hex()
    fields = [str(len(g.q)), str(len(g.A)), "1", tol]
    for row in g.P+g.A+[g.q]:
        fields.extend(map(encode, row))
    for row, absent in ((g.lo, "-inf"), (g.hi, "inf")):
        fields.extend(absent if v is None else encode(v) for v in row)
    return (" ".join(fields)+"\n").encode("ascii")


def gap(f, optimum):
    return abs(f-optimum)/(1+abs(optimum))


def prepare():
    items, payload = [], bytearray()
    for case, (g, truth, x, y) in cases():
        optimum = known(g, truth, x, y)
        if case == "wide":
            res, f = metrics(g, [0]*32, [0]*32)
            require(optimum == -F(1, 2048) and max(res) < F("1e-7")
                    and gap(f, optimum) == F(1, 2049) > F("1e-4"), "negative control")
        if case == "flat":
            require(known(g, SOL, [0, -1, 1], y) == optimum, "nonunique control")
        for tol in ("1e-4", "1e-7"):
            for name in VIEWS:
                V, R, c = view(g, name)
                h = transform(g, V, R, c)
                require(transform(h, invert(V), invert(R), 1/c) == g, "round trip")
                z = back(invert(R), x, 1/c) if truth == PI else back(invert(V), x)
                dual = back(invert(R), y, 1/c) if truth == SOL else []
                value = known(h, truth, z, dual)
                require(value is None or value == c*optimum, "objective transform")
                payload.extend(wire(h, tol))
                items.append((case, tol, name, truth, g, h, V, R, c, optimum))
    return items, bytes(payload)


def score(item, line):
    case, label, name, truth, g, h, V, R, c, optimum = item
    tol = F(label)
    status, *tokens = line.split()
    row = dict(case=case, tol=label, view=name, truth=truth, status=status,
               status_ok=int(status == truth), raw_kkt="", raw_obj_ok="", raw_ray="",
               primal="", stationarity="", normal="", kkt="", ray="",
               optimum=optimum, f="", gap="", obj_ok="", accepted=0)
    n, m = len(V), len(R)
    count = n+m+{PI: m, DI: n}.get(status, 0)
    if status not in (SOL, PI, DI):
        require(status in ("limit", "numerical", "profile_limit"), "unknown driver status")
        return row
    require(len(tokens) == count, "malformed driver result")
    values = list(map(float, tokens))
    if status == SOL and all(map(math.isfinite, values)):
        z, w = list(map(F, values[:n])), list(map(F, values[n:]))
        raw, value = metrics(h, z, w)
        row["raw_kkt"] = int(max(raw) <= tol)
        res, f = metrics(g, back(V, z), back(R, w, c))
        require(value == f*c, "returned objective transform")
        row.update(zip(("primal", "stationarity", "normal"),
                       (format(float(r), ".9g") for r in res), strict=True))
        row.update(f=f, kkt=int(max(res) <= tol))
        if truth == SOL:
            error = gap(f, optimum)
            row.update(gap=format(float(error), ".9g"), obj_ok=int(error <= tol),
                       raw_obj_ok=int(gap(value, c*optimum) <= tol),
                       accepted=int(max(res) <= tol and error <= tol))
    elif status in (PI, DI) and all(map(math.isfinite, values[n+m:])):
        d = list(map(F, values[n+m:]))
        mapped = back(R, d, c) if status == PI else back(V, d)
        row.update(raw_ray=int(ray(h, status, d)), ray=int(ray(g, status, mapped)))
        row["accepted"] = int(status == truth and row["raw_ray"] and row["ray"])
    return row


def controls(items):
    fixtures = dict(cases())
    for item in items:
        case, _, name, truth, _, _, V, R, c, _ = item
        zero = " 0"*(len(V)+len(R))
        _, _, x, y = fixtures[case]
        data = back(invert(R), x, 1/c) if truth == PI else back(invert(V), x)
        if truth == SOL:
            data += back(invert(R), y, 1/c)
        line = truth + ("" if truth == SOL else zero) + "".join(f" {float(v)!r}" for v in data)
        require(score(item, line)["accepted"], "planted answer failed scoring")
        if case == "wide":
            r = score(item, SOL+zero)
            require(r["kkt"] and not r["obj_ok"] and not r["accepted"], "false accept")
        if case == "flat" and name == "identity":
            require(score(item, SOL+" 0 -1 1 0 0 1")["accepted"], "alternate minimizer")
        if case in ("cycle", "recession"):
            bad = PI+zero+" -1 0 0" if case == "cycle" else DI+zero+" 0 -1 0"
            require(not score(item, bad)["accepted"], "invalid ray")
    for unsafe in (F(1, 3), F(2)**-1075, F(2)**-1023, F(2)**1024):
        try:
            wire(QP([[unsafe]], [], [0], [], []), "1e-4")
        except (ValueError, OverflowError):
            continue
        raise ValueError("unsafe input not rejected")


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--plan", action="store_true", help="check controls and print freeze only")
    args = ap.parse_args()
    items, payload = prepare()
    controls(items)
    files = {p: (ROOT/p).read_bytes() for p in
             ("gate.py", "PLAN.md", "../audit/driver.cpp", "../qp.hpp")}
    plan = {"sources": {p: digest(b) for p, b in files.items()},
            "stdin_sha256": digest(payload), "calls": len(items), "flags": FLAGS}
    if args.plan:
        print(json.dumps(plan, sort_keys=True, indent=2))
        return 0
    require(plan == json.loads((ROOT/"freeze.json").read_bytes()), "freeze mismatch")
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp)
        (work/"qp.hpp").write_bytes(files["../qp.hpp"])
        (work/"driver.cpp").write_bytes(files["../audit/driver.cpp"])
        subprocess.run(["g++", *FLAGS, "-I.", "driver.cpp", "-o", "driver"],
                       cwd=work, check=True, timeout=90)
        result = subprocess.run(["./driver"], input=payload, cwd=work, check=True,
                                stdout=subprocess.PIPE, timeout=30)
    rows = [score(i, s) for i, s in zip(items, result.stdout.decode("ascii").splitlines(),
                                        strict=True)]
    out = csv.DictWriter(sys.stdout, [*rows[0], "vs_identity"], lineterminator="\n")
    out.writeheader()
    base = {}
    for r in rows:
        key = r["case"], r["tol"]
        if r["view"] == "identity":
            base[key] = r["accepted"]
            r["vs_identity"] = "base"
        else:
            r["vs_identity"] = ("both_fail", "gain", "loss", "both_pass")[
                2*base[key]+r["accepted"]]
        out.writerow(r)
    return int(not all(r["accepted"] for r in rows))


if __name__ == "__main__":
    sys.exit(main())
