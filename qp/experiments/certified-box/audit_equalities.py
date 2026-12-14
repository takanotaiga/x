"""Offline exact equality repair test for controls --audit-mixed; never a solver API."""
from collections import Counter
from fractions import Fraction as Q
from math import inf, isfinite
import sys


def dot(a, b):
    return sum((x * y for x, y in zip(a, b)), Q(0))


def multiply(a, x):
    return [dot(r, x) for r in a]


def residuals(a, low, high, x):
    count = [0, 0]  # equality, inequality
    for z, l, u in zip(multiply(a, x), low, high):
        if not l <= z <= u:
            count[int(l != u)] += 1
    return tuple(count)


def repair(a, b, x):
    """Apply the exact pivot corrections; leave all nonpivot coordinates fixed."""
    n = len(x)
    rows = [r + [t - dot(r, x)] for r, t in zip(a, b)]
    pivots = []
    for j in range(n):
        k = len(pivots)
        nz = [i for i in range(k, len(rows)) if rows[i][j]]
        if not nz:
            continue
        i = max(nz, key=lambda i: abs(rows[i][j]))
        rows[k], rows[i] = rows[i], rows[k]
        v = rows[k][j]
        pivot = rows[k] = [e / v for e in rows[k]]
        for i, row in enumerate(rows):
            if i != k and row[j]:
                rows[i] = [e - row[j] * p for e, p in zip(row, pivot)]
        pivots.append(j)
    if any(r[-1] for r in rows[len(pivots):]):
        return None
    out = x[:]
    for r, j in zip(rows, pivots):
        out[j] += r[-1]
    return out


def gap_bound(p, a, q, low, high, x, y, tau):
    # Use exact bounds from singleton rows; these can be tighter than the
    # production experiment's outward-rounded binary64 box.
    lower, upper = [-inf] * len(x), [inf] * len(x)
    for r, l, u in zip(a, low, high):
        nz = [(j, t) for j, t in enumerate(r) if t]
        if len(nz) == 1:
            j, t = nz[0]
            if t < 0:
                l, u = u, l
            left = l / t if isfinite(l) else -inf
            right = u / t if isfinite(u) else inf
            lower[j] = max(lower[j], left)
            upper[j] = min(upper[j], right)
    if not all(isfinite(z) for z in lower + upper):
        return None
    px = multiply(p, x)
    g = [h + c + dot(col, y) for h, c, col in zip(px, q, zip(*a))]
    gap = sum(t * (z - (l if t > 0 else u))
              for t, z, l, u in zip(g, x, lower, upper))
    for t, z, l, u in zip(y, multiply(a, x), low, high):
        if t:
            b = u if t > 0 else l
            if not isfinite(b):
                return None
            gap += t * (b - z)
    f = dot(x, px) / 2 + dot(q, x)
    assert gap >= 0
    return gap, gap <= tau * (1 + max(Q(0), f - gap, -f))


def read(line):
    stream = iter(line.split())
    n, m, decision, reason = (int(next(stream)) for _ in range(4))
    assert 5 <= n <= 11 and 4 < m <= 4 + 3*n
    tau = Q(float(next(stream)))

    def vector(k):
        v = [float(next(stream)) for _ in range(k)]
        return [Q(z) if isfinite(z) else z for z in v]

    p, a = [vector(n) for _ in range(n)], [vector(n) for _ in range(m)]
    q, low, high = vector(n), vector(m), vector(m)
    target, planted_y, x, y = vector(n), vector(m), vector(n), vector(m)
    assert not list(stream)
    assert (decision, reason) == (0, 3)  # unchanged C++ gate: infeasible_point
    return p, a, q, low, high, target, planted_y, x, y, tau


def tests():
    # No binary64 coordinate solves 3x=1, despite rounding the product to 1.
    x = Q(1.0 / 3)
    assert 3 * float(x) == 1 and 3 * x - 1 == -Q(1, 2**54)
    p, a, q, l, u = [[Q(1)]], [[Q(3)], [Q(1)]], [Q(0)], [Q(1), Q(-1)], [Q(1), Q(1)]
    z = repair(a[:1], l[:1], [x])
    assert z == [Q(1, 3)] and residuals(a, l, u, z) == (0, 0)
    assert dot(z, multiply(p, z)) / 2 == Q(1, 18)
    assert gap_bound(p, a, q, l, u, z, [-Q(1, 9), Q(0)], Q(0)) == (0, True)
    a = [[Q(0), Q(2)], [Q(0), Q(6)]]
    assert repair(a, [Q(1), Q(3)], [Q(7), Q(0)]) == [Q(7), Q(1, 2)]
    assert repair(a, [Q(1), Q(4)], [Q(7), Q(0)]) is None


def main():
    tests()
    counts = Counter()
    max_bits = max_rows = max_repair_delta = 0
    for line in sys.stdin:
        p, a, q, low, high, optimum, optimum_y, x, y, tau = read(line)
        ax = multiply(a, optimum)
        assert residuals(a, low, high, optimum) == (0, 0)
        assert all(z + c + dot(col, optimum_y) == 0
                   for z, c, col in zip(multiply(p, optimum), q, zip(*a)))
        assert all(not t or z == (u if t > 0 else l)
                   for z, t, l, u in zip(ax, optimum_y, low, high))
        eq, ineq = residuals(a, low, high, x)
        counts["records"] += 1
        counts["raw equality only" if eq and not ineq else
               "raw inequality only" if ineq and not eq else
               "raw both" if eq and ineq else "raw feasible"] += 1
        equalities = [(r, l) for r, l, u in zip(a, low, high) if l == u and isfinite(l)]
        mat, rhs = zip(*equalities)
        max_rows = max(max_rows, len(mat))
        z = repair(mat, rhs, x)
        assert z is not None
        re, ri = residuals(a, low, high, z)
        assert not re
        max_bits = max(max_bits, *(v.denominator.bit_length() for v in z))
        max_repair_delta = max(max_repair_delta, *(abs(v-w) for v, w in zip(x, z)))
        if ri:
            counts["repaired but inequality fails"] += 1
            continue
        counts["repaired feasible"] += 1
        checked = gap_bound(p, a, q, low, high, z, y, tau)
        if checked is None:
            counts["feasible but no bound"] += 1
            continue

        def objective(v):
            return dot(v, multiply(p, v)) / 2 + dot(q, v)

        true_gap = objective(z) - objective(optimum)
        bound, passed = checked
        assert 0 <= true_gap <= bound
        if passed:
            assert true_gap <= tau * (1 + abs(objective(optimum)))
        counts["certified" if passed else "feasible but gap too wide"] += 1
    assert counts["records"] == 48
    print(dict(counts))
    print("max equality rows:", max_rows, "max denominator bits:", max_bits,
          "max coordinate correction:", float(max_repair_delta))


if __name__ == "__main__":
    if not __debug__:
        raise SystemExit("run without -O")
    main()
