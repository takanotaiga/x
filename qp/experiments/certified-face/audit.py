"""Independent exact oracle and reproducible checks for the C++20 experiment."""
import argparse
from collections import Counter, defaultdict
from fractions import Fraction as Q
from math import inf, isfinite
import random
import subprocess

if not __debug__:
    raise SystemExit("use Python without -O")

MIXED = ("coupled", "banded", "redundant", "semidefinite", "non_dyadic", "scaled")
NEW = MIXED + ("free_small", "free_large", "inconsistent", "unbounded")


def number(t):
    z = float(t)
    return Q(z) if isfinite(z) else z


def dot(a, b):
    return sum((x*y for x, y in zip(a, b, strict=True)), Q(0))


def mv(a, x):
    return [dot(r, x) for r in a]


def psd(p):
    assert p == [list(row) for row in zip(*p)]
    a = [row[:] for row in p]
    for i, r in enumerate(a):
        assert r[i] >= 0
        if not r[i]:
            assert not any(r[i:])
        else:
            for j in range(i+1, len(a)):
                t = a[j][i] / r[i]
                for k in range(i+1, len(a)):
                    a[j][k] -= t*r[k]


def stationary(p, q):
    # Full-rank unplanted cases: solve by exact elimination, not modular lifting.
    a = [row + [-c] for row, c in zip(p, q, strict=True)]
    for i in range(len(p)):
        pivot = a[i][i]
        assert pivot > 0
        r = a[i] = [z/pivot for z in a[i]]
        for j, other in enumerate(a):
            if j != i:
                a[j] = [z - other[i]*t for z, t in zip(other, r)]
    return [r[-1] for r in a]


def feasible(a, l, u, x):
    return all(lo <= z <= hi for z, lo, hi in zip(mv(a, x), l, u, strict=True))


def kkt(p, a, q, l, u, x, y):
    assert len(x) == len(q) and len(y) == len(l)
    assert feasible(a, l, u, x)
    g = [t+c for t, c in zip(mv(p, x), q, strict=True)]
    for row, lo, hi, t in zip(a, l, u, y, strict=True):
        if t:
            assert dot(row, x) == (hi if t > 0 else lo)
            g = [v + t*w for v, w in zip(g, row)]
    assert not any(g)


def old_cases(stream):
    for line in stream:
        tokens = iter(line.split())
        family = next(tokens)
        n, m, status, reason = (int(next(tokens)) for _ in range(4))
        tau = number(next(tokens))

        def vec(k):
            return [number(next(tokens)) for _ in range(k)]

        p, a = [vec(n) for _ in range(n)], [vec(n) for _ in range(m)]
        q, lower, upper, x, y = vec(n), vec(m), vec(m), vec(n), vec(m)
        if family == "rational":
            x = [(lower[i] if y[i] < 0 else upper[i]) / a[i][i] for i in range(n)]
        # The previous bridge emits a point or ray, except for a refusal.
        tail = [number(z) for z in tokens]
        yield family, (p, a, q, lower, upper, x, y), tau, (status, reason, tail)


def problem(rng, family):
    if family in ("free_small", "free_large"):
        n = rng.randint(2, 5) if family == "free_small" else rng.randint(14, 20)
        b = [[Q(rng.randint(-3, 3)) for _ in range(n)] for _ in range(n)]
        p = [[dot(r, s) + int(i == j) for j, s in enumerate(b)] for i, r in enumerate(b)]
        q = [Q(rng.randint(-7, 7)) for _ in range(n)]
        return p, [], q, [], [], stationary(p, q), []
    n = rng.randint(8, 18)
    if family in ("inconsistent", "unbounded"):
        p = [[Q(i == j) for j in range(n)] for i in range(n)]
        a = [row[:] for row in p]
        q = [Q(0)] * n
        l, u = [Q(-1)]*n, [Q(1)]*n
        j = rng.randrange(n)
        if family == "inconsistent":
            a.append(a[j][:])
            l.append(Q(rng.randint(2, 7)))
            u.append(inf)
        else:
            p[j][j] = 0
            q[j] = -Q(rng.randint(1, 7))
            u[j] = inf
        return p, a, q, l, u, [Q(0)]*n, [Q(0)]*len(l)

    def random_row(band=False):
        start = rng.randrange(n-3) if band else 0
        end = start + 4 if band else n
        return [Q(rng.choice((-3, -2, -1, 1, 2, 3))) if start <= i < end else Q(0)
                for i in range(n)]

    def scale():
        return Q(2)**rng.randint(-9, 9) if family == "scaled" else Q(1)

    def multiplier():
        return Q(rng.randint(1, 8), 4)

    band = family == "banded"
    rank = n-2 if family == "semidefinite" else n
    b = [random_row(band) for _ in range(rank)]
    p = [[dot(r, s) + int(i == j and rank == n) for j, s in enumerate(zip(*b))]
         for i, r in enumerate(zip(*b))]
    x = [Q(rng.randint(-7, 7), 4) for _ in range(n)]
    constraints = []
    for i in range(2 + rng.randrange(3)):
        row = random_row(band)
        v = dot(row, x)
        constraints.append((row, v, v, multiplier()*rng.choice((-1, 1))))
    for i in range(2 + rng.randrange(3)):
        row = random_row(band)
        v = dot(row, x)
        t = multiplier()
        constraints.append((row, -inf, v, t) if i % 2 else (row, v, inf, -t))
    for i in range(4):
        row = random_row(band)
        v = dot(row, x)
        constraints.append((row, v-1, v+3, Q(0)))
    if family == "redundant":
        for r, l, u, t in constraints[:4]:
            constraints.append(([-2*z for z in r], -2*u, -2*l, Q(0)))
    rng.shuffle(constraints)
    # Change original variable coordinates and row scales. In non_dyadic,
    # optimal coordinates and duals typically cannot be stored in binary64.
    def factor():
        if family == "non_dyadic":
            return Q(rng.choice((3, 5, 7, 11, 13)))
        return scale()

    d = [factor() for _ in range(n)]
    p = [[z*d[i]*d[j] for j, z in enumerate(row)] for i, row in enumerate(p)]
    x = [v/s for v, s in zip(x, d)]
    a, low, high, y = [], [], [], []
    for row, l, u, t in constraints:
        w = factor()
        a.append([z*w*s for z, s in zip(row, d)])
        low.append(l*w if isfinite(l) else l)
        high.append(u*w if isfinite(u) else u)
        y.append(t/w)
    q = [-z-dot(r, y) for z, r in zip(mv(p, x), zip(*a))]
    return p, a, q, low, high, x, y


def fresh_cases(seed):
    rng = random.Random(seed)
    for name in NEW:
        for _ in range(24):
            yield name, problem(rng, name), Q(1e-7), None


def encode(case):
    _, (p, a, q, l, u, _, _), tau, _ = case

    def field(z):
        # A change of test precision would invalidate the oracle.
        f = float(z)
        assert number(f) == z
        return repr(f)

    return (f"{len(q)} {len(l)} " +
            " ".join(field(v) for row in [[tau], *p, *a, q, l, u] for v in row) + "\n")


def verify(case, record, stats):
    name, (p, a, q, l, u, x_star, y_star), tau, baseline = case
    n, m = len(q), len(l)
    psd(p)
    bad = name in ("conflict", "inconsistent")
    ray = name in ("descent", "unbounded")
    if not bad and not ray:
        kkt(p, a, q, l, u, x_star, y_star)
    tokens = iter(record.split())
    decision, reason, attempts, recovered = (int(next(tokens)) for _ in range(4))
    assert 0 <= attempts <= 4 and recovered in (0, 1) and 0 <= decision <= 7
    assert not attempts or not decision
    if baseline:
        assert baseline[:2] == (decision, reason)
        assert not decision or not recovered
    stats["cases"] += 1
    stats["attempts"] += attempts
    stats["refused"] += int(not decision)
    stats["skipped"] += int(not attempts and not decision)
    stats["rescued"] += recovered
    if recovered:
        assert attempts and not decision and not bad and not ray

        def scalar():
            num, den, exp = (int(next(tokens)) for _ in range(3))
            assert abs(num) <= 2**29 and 1 <= den <= 2**29 and -1074 <= exp <= 1023
            return Q(num, den)*Q(2)**exp

        x, y = [scalar() for _ in range(n)], [scalar() for _ in range(m)]
        kkt(p, a, q, l, u, x, y)
    else:
        values = [number(z) for z in tokens]
        if baseline:
            assert baseline[2] == values
        if decision == 6:
            assert bad and len(values) == m
            assert not any(mv(zip(*a), values))
            support = sum(z*(hi if z > 0 else lo) for z, lo, hi in zip(values,l,u) if z)
            assert isfinite(support) and support < 0
            stats["rays"] += 1
            return
        if decision == 7:
            assert ray and len(values) == n
            assert feasible(a, l, u, x_star) and not any(mv(p, values)) and dot(q, values) < 0
            assert all((v <= 0 or hi == inf) and (v >= 0 or lo == -inf)
                       for v, lo, hi in zip(mv(a, values), l, u))
            stats["rays"] += 1
            return
        if not decision:
            assert not values
            stats["remaining"] += 1
            return
        assert not bad and not ray and len(values) == n
        x = values
        stats["base"] += 1
    assert not list(tokens)
    assert feasible(a, l, u, x)

    def objective(v):
        return dot(v, mv(p, v))/2 + dot(q, v)

    best = objective(x_star)
    gap = (objective(x)-best)/(1+abs(best))
    assert 0 <= gap <= tau and (not gap or decision in (3, 5))
    if recovered:
        assert not gap


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("driver")
    source = parser.add_mutually_exclusive_group(required=True)
    source.add_argument("--old", type=argparse.FileType("r"))
    source.add_argument("--seed", type=lambda s: int(s, 0))
    args = parser.parse_args()
    cases = list(old_cases(args.old) if args.old else fresh_cases(args.seed))
    rows = subprocess.run([args.driver], input="".join(map(encode, cases)), text=True,
                          check=True, stdout=subprocess.PIPE).stdout.splitlines()
    groups = defaultdict(Counter)
    for case, record in zip(cases, rows, strict=True):
        verify(case, record, groups[case[0]])
    total = sum(groups.values(), Counter())
    columns = ["cases", "base", "rays", "refused", "skipped", "attempts", "rescued", "remaining"]
    print("family", *columns)
    for name, counts in [*groups.items(), ("total", total)]:
        print(name, *(counts[k] for k in columns))
    if args.old:
        assert total["cases"] == 480 and all(s["cases"] == 48 for s in groups.values())
        assert total["base"] == 239 and total["rays"] == 96
        assert groups["mixed"]["rescued"] >= 40
    else:
        assert all(groups[name]["cases"] == 24 for name in NEW)
        focus = sum((groups[name] for name in MIXED), Counter())
        print("six-family rescue:", focus["rescued"], "/", focus["refused"])
        assert focus["refused"] and focus["rescued"]*4 >= focus["refused"]*3
        assert total["rays"] == 48
    print("audit OK")


if __name__ == "__main__":
    main()
