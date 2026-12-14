"""Original-unit Fraction audit; no numerical library or solver used for scoring."""
import argparse
from collections import Counter, defaultdict
from fractions import Fraction as Q
from math import ceil, inf, isfinite
from pathlib import Path
import random
from statistics import median
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "certified-face"))
import audit as oracle

if not __debug__:
    raise SystemExit("use Python without -O")

PREVIOUS_SEED = 0x178a240e805f96dd
FAMILIES = ("dense", "scaled_band", "slack", "active", "nearly",
            "singular", "indefinite", "impossible")
REASONS = ("verified", "no_curvature", "no_solution", "invalid_point",
           "infeasible_point", "above_budget", "arithmetic_limit")
EXCLUDE = ("inconsistent", "unbounded", "singular", "indefinite", "impossible",
           "semidefinite")


def fresh(seed):
    rng = random.Random(seed)
    for name in FAMILIES:
        for _ in range(16):
            n = rng.randint(10, 24)
            p = [[Q(i == j) for j in range(n)] for i in range(n)]
            q = [Q(rng.randint(-17, 17), 8) for _ in range(n)]
            a, l, u, y = [], [], [], []
            if name in ("dense", "slack", "active"):
                b = [[Q(rng.randint(-4, 4)) for _ in range(n)] for _ in range(n)]
                for i in range(n):
                    for j in range(n):
                        p[i][j] += oracle.dot(b[i], b[j])
            if name == "scaled_band":
                shifts = [Q(2)**rng.randint(-10, 10) for _ in range(n)]
                for i, factor in enumerate(shifts):
                    q[i] *= factor
                    p[i][i] = (3+rng.randrange(4))*factor**2
                    if i:
                        p[i][i-1] = p[i-1][i] = -factor*shifts[i-1]
            if name in ("nearly", "singular", "indefinite"):
                off = {"nearly": 1-Q(2)**-rng.randint(26, 41),
                       "singular": Q(1), "indefinite": Q(rng.randint(2, 5))}[name]
                p[0][1] = p[1][0] = off
            if name == "active":
                k = rng.randint(1, 4)
                z = [Q(rng.choice((-1, 1))) for _ in range(k)]
                tail = [c+oracle.dot(r[:k], z) for r, c in zip(p[k:], q[k:])]
                x = z + oracle.stationary([r[k:] for r in p[k:]], tail)
                # Enforce one-sided integer box faces. The remaining coordinates
                # solve an unplanted dense system, usually with large fractions.
                for i in range(n):
                    a.append([Q(i == j) for j in range(n)])
                    l.append(Q(-1) if i < k and x[i] < 0 else -Q(1024))
                    u.append(Q(1) if i < k and x[i] > 0 else Q(1024))
                    if i < k:
                        v = oracle.dot(p[i], x)
                        q[i] = -x[i]*(ceil(abs(v))+4)
                        y.append(-q[i]-v)
                    else:
                        y.append(Q(0))
            elif name == "impossible":
                q[0] = Q(0)
                a = [[Q(3)] + [Q(0)]*(n-1)]
                l, u, y = [Q(1)], [Q(1)], [-Q(1, 9)]
                x = [Q(1, 3)] + [-z for z in q[1:]]
            elif name in ("singular", "indefinite"):
                x = []  # deliberately no PSD/optimum assumption on these inputs
            else:
                x = oracle.stationary(p, q)
            if name == "slack":
                for _ in range(n//2):
                    row = [Q(rng.randint(-5, 5)) for _ in range(n)]
                    v = oracle.dot(row, x)
                    a.append(row)
                    l.append(Q(ceil(v)-3))
                    u.append(Q(ceil(v)+3))
                    y.append(Q(0))
            yield name, (p, a, q, l, u, x, y), Q(1e-7), None


def run(executable, cases, *opts):
    return subprocess.run([executable, *opts], check=True, text=True, stdout=subprocess.PIPE,
                          input="".join(map(oracle.encode, cases))).stdout.splitlines()


def proof_check(p, delta, values):
    n = len(p)
    assert delta > 0 and isfinite(delta)
    assert len(values) in (0, n*n) and all(abs(z) <= 2**22 for z in values)
    if not values:
        values = [0]*(n*n)
    factor = [[Q(v, 2**21) for v in values[i*n:(i+1)*n]] for i in range(n)]
    assert all(not any(row[i+1:]) for i, row in enumerate(factor))
    scales = []
    for i in range(n):
        d = p[i][i]
        assert d > 0
        e = d.numerator.bit_length() - d.denominator.bit_length()
        scale = Q(2)**(-(e//2))
        assert 1 <= d*scale*scale < 4
        scales.append(scale)
    lower = [[z*scales[i]*scales[j] - (delta if i == j else 0)
              for j, z in enumerate(row)] for i, row in enumerate(p)]
    oracle.psd(lower)  # independently prove the proposed lower bound
    for i, r in enumerate(lower):
        row = [v-oracle.dot(factor[i], factor[j]) for j, v in enumerate(r)]
        assert row[i] >= sum(abs(z) for j, z in enumerate(row) if i != j)
    return scales


def check(case, line):
    name, (p, a, q, l, u, target, ystar), tau, _ = case
    if name not in ("inconsistent", "unbounded", "singular", "indefinite"):
        oracle.psd(p)
        oracle.kkt(p, a, q, l, u, target, ystar)
    stream = iter(line.split())
    k = int(next(stream))
    assert 0 <= k < len(REASONS)
    if name in ("singular", "semidefinite", "unbounded", "indefinite"):
        assert k == 1
    if k:
        assert not list(stream)
        return REASONS[k], None
    assert name not in EXCLUDE
    delta, count = oracle.number(next(stream)), int(next(stream))
    shifts = proof_check(p, delta, [int(next(stream)) for _ in range(count)])
    x = [oracle.number(next(stream)) for _ in q]
    y = [oracle.number(next(stream)) for _ in l]
    assert not list(stream) and all(map(isfinite, x+y))
    assert oracle.feasible(a, l, u, x)
    g = [t+c for t, c in zip(oracle.mv(p, x), q)]
    slack = Q(0)
    for r, low, high, z in zip(a, l, u, y):
        if z:
            rhs = high if z > 0 else low
            assert isfinite(rhs)
            slack += z*(rhs-oracle.dot(r, x))
            g = [v+z*coef for v, coef in zip(g, r)]
    bound = slack + sum((v*s)**2 for v, s in zip(g, shifts))/(2*delta)

    def f(v):
        return oracle.dot(v, oracle.mv(p, v))/2 + oracle.dot(q, v)

    opt, fx = f(target), f(x)
    assert 0 <= fx-opt <= bound
    assert bound <= tau*(1+max(0, fx-bound, -fx))
    normalized = (fx-opt)/(1+abs(opt))
    assert normalized <= tau
    return REASONS[k], normalized


def timing(program):
    cases = [c for c in oracle.fresh_cases(PREVIOUS_SEED) if c[0] == "free_large"]
    # Recheck each result with the exact oracle before timing.
    assert len(cases) == 24
    for c, row in zip(cases, run(program, cases), strict=True):
        assert check(c, row)[0] == "verified"
    times = run(program, cases, "--timing")
    assert len(times) == len(cases)*15
    med = []
    for i, case in enumerate(cases):
        rows = [list(map(float, row.split())) for row in times[15*i:15*i+15]]
        assert all(n == len(case[1][2]) and k == j and min(a,b,c) > 0
                   for j, (n,k,a,b,c) in enumerate(rows))
        med.append(tuple(median(c) for c in list(zip(*rows))[2:]))
    print("median of per-problem median microseconds: prepare, fresh, cached")
    print(*(round(median(z), 3) for z in zip(*med)))
    print("median paired ratio of fresh/cached:", round(median(b/c for a,b,c in med), 3))
    print("cached checks faster:", sum(c < b for a,b,c in med), "/", len(med))


def main():
    p = argparse.ArgumentParser()
    p.add_argument("driver")
    arg = p.add_mutually_exclusive_group(required=True)
    arg.add_argument("--previous", metavar="FACE_DRIVER")
    arg.add_argument("--seed", type=lambda z: int(z, 0))
    arg.add_argument("--timing", action="store_true")
    args = p.parse_args()
    if args.timing:
        timing(args.driver)
        return
    counts, worst = defaultdict(Counter), defaultdict(Q)
    if args.previous:
        cases = list(oracle.fresh_cases(PREVIOUS_SEED))
        base = run(args.previous, cases)
        assert len(cases) == 240 and len(base) == len(cases)
    else:
        cases = list(fresh(args.seed))
        assert len(cases) == 128
    for i, (case, line) in enumerate(zip(cases, run(args.driver, cases), strict=True)):
        name = case[0]
        verdict, loss = check(case, line)
        counts[name][verdict] += 1
        if loss is not None:
            worst[name] = max(worst[name], loss)
        if args.previous:
            oracle.verify(case, base[i], Counter())
            record = base[i].split()
            primal = int(record[0]) in range(1,6) or int(record[3]) == 1
            if primal and loss is not None:
                counts[name]["both"] += 1
            if primal and loss is None:
                counts[name]["face_only"] += 1
            if not primal and loss is not None:
                counts[name]["curvature_only"] += 1
            if int(record[0]) in (6, 7):
                counts[name]["face_ray"] += 1
    columns = list(REASONS)
    if args.previous:
        columns += ["both", "face_only", "curvature_only", "face_ray"]
    print("family", *columns, "max_true_normalized_error")
    for name, v in counts.items():
        print(name, *(v[k] for k in columns), float(worst[name]) if v["verified"] else "-")
    totals = sum(counts.values(), Counter())
    print("total", *(totals[k] for k in columns), float(max(worst.values())))
    if args.previous:
        assert counts["free_large"]["curvature_only"] == 24
    else:
        assert sum(counts[k]["verified"] for k in FAMILIES[:3])*5 >= 48*4
    print("audit OK")


if __name__ == "__main__":
    main()
