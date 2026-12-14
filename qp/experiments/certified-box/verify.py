"""Optional independent test oracle: ./controls --emit | python3 verify.py

No dependency of the C++ experiment. Reconstruct exact rationals from the
round-trip binary64 fields. Check PSD, the planted problems' KKT witnesses and
every accepted primal or ray, without using the candidate's support bound.
"""
from collections import Counter, defaultdict
from fractions import Fraction as Q
from math import inf, isfinite
import sys

if not __debug__:
    raise SystemExit("run without -O so all checks are active")


def number(token):
    value = float(token)
    return Q(value) if isfinite(value) else value


def dot(a, b):
    return sum((x * y for x, y in zip(a, b)), Q(0))


def product(matrix, x):
    return [dot(row, x) for row in matrix]


def check_psd(matrix):
    # Exact LDL by successive Schur complements; a zero pivot of a PSD
    # matrix must have a zero row in the remaining Schur complement.
    assert matrix == [list(row) for row in zip(*matrix)]
    d = [row[:] for row in matrix]
    for j, row in enumerate(d):
        pivot = row[j]
        assert pivot >= 0
        if not pivot:
            assert not any(row[j:])
            continue
        for i in range(j + 1, len(matrix)):
            ratio = d[i][j] / pivot
            for k in range(j + 1, len(matrix)):
                d[i][k] -= ratio * row[k]


def verify(line):
    stream = iter(line.split())
    family = next(stream)
    n, m, status, why = (int(next(stream)) for _ in range(4))
    tau = number(next(stream))

    def vec(length):
        return [number(next(stream)) for _ in range(length)]

    p = [vec(n) for _ in range(n)]
    a = [vec(n) for _ in range(m)]
    q, lower, upper, target, y = vec(n), vec(m), vec(m), vec(n), vec(m)
    check_psd(p)

    def feasible(x):
        return all(lo <= z <= hi for lo, z, hi in zip(lower, product(a, x), upper))

    def objective(x):
        return dot(x, product(p, x)) / 2 + dot(q, x)

    loss = None
    if family == "conflict":
        assert status == 6  # separating_ray
        r = vec(m)
        assert not any(product(zip(*a), r))
        assert sum(t * (hi if t > 0 else lo)
                   for t, lo, hi in zip(r, lower, upper) if t) < 0
    elif family == "descent":
        assert status == 7 and feasible(target)  # recession_ray
        r = vec(n)
        assert not any(product(p, r)) and dot(q, r) < 0
        for z, lo, hi in zip(product(a, r), lower, upper):
            assert not ((z > 0 and hi != inf) or (z < 0 and lo != -inf))
    else:
        if family == "rational":
            target = [(lower[i] if y[i] < 0 else upper[i]) / a[i][i] for i in range(n)]
        assert feasible(target)
        assert all(c + h + g == 0 for c, h, g in
                   zip(q, product(p, target), product(zip(*a), y)))
        for ax, t, lo, hi in zip(product(a, target), y, lower, upper):
            assert t == 0 or (t < 0 and ax == lo) or (t > 0 and ax == hi)
        if status:
            assert 1 <= status <= 5
            x = vec(n)
            assert feasible(x)
            best = objective(target)
            loss = (objective(x) - best) / (1 + abs(best))
            assert 0 <= loss <= tau
            assert not loss or status in (3, 5)  # stock_bounded or projected_bounded
    assert not list(stream)
    return (family, status, why), loss


counts = Counter()
worst = defaultdict(Q)
for index, record in enumerate(sys.stdin, 1):
    try:
        key, gap = verify(record)
    except Exception as error:
        raise RuntimeError(f"failed to verify record {index}") from error
    counts[key] += 1
    if gap is not None:
        worst[key[0]] = max(worst[key[0]], gap)

expected = ("tree", "flat", "shifted", "interior", "mixed", "rational",
            "uncovered", "conflict", "descent", "cut")
assert sum(counts.values()) == 480
for name in expected:
    assert sum(c for k, c in counts.items() if k[0] == name) == 48
print("family, decision, reason:", dict(counts))
print("worst normalized gap by accepting family:", {k: float(v) for k, v in worst.items()})
