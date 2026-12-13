"""Deterministic small QPs with analytical witnesses, not benchmark traces."""
from dataclasses import dataclass
from fractions import Fraction as F
from math import inf

import numpy as np


@dataclass
class Case:
    name: str
    P: np.ndarray
    A: np.ndarray
    q: np.ndarray
    l: np.ndarray
    u: np.ndarray
    truth: str
    witness: tuple
    y: tuple


def case(name, P, A, q, l, u, truth, witness, y=()):
    return Case(name, np.asarray(P, float), np.asarray(A, float).reshape(len(l), len(q)),
                np.asarray(q, float), np.asarray(l, float), np.asarray(u, float),
                truth, tuple(witness), tuple(y))


OK, PI, DI = "solved", "primal_infeasible", "dual_infeasible"


def core():
    I, Z, S = np.eye(2), np.zeros((2, 2)), np.ones((2, 2))
    M = I + S
    v = F(1e-13)
    yield case("tiny_pd_free", 1e-13*M, [], [-1, -1], [], [], OK, [1/(3*v)]*2)
    yield case("tiny_eq", I, [[v, v]], [0, 0], [1], [1], OK, [1/(2*v)]*2, [-1/(2*v*v)])
    yield case("tiny_cap", Z, [[v, v]], [-1, -1], [-inf], [1], OK, [1/(2*v)]*2, [1/v])
    yield case("zero_vs_huge", I, [[1, 1], [0, 0]], [0, 0], [1e8, 1], [1e8, 1], PI, [0, -1])
    yield case("free_vs_conflict", I, [[1, 1], [0, 1], [0, 1]], [-1e9, 0],
               [-inf, 0, 1], [inf, 0, 1], PI, [0, 1, -1])
    yield case("free_vs_small", I, [[1, 1], [0, 1]], [-1e9, 1],
               [-inf, 10], [inf, inf], OK, [1e9, 10], [0, -11])
    yield case("huge_conflict", I, S, [0, 0], [1e9, 1e9+1], [1e9, 1e9+1], PI, [1, -1])
    yield case("huge_null_slope", S, [], [-1e9, -999999999], [], [], DI, [1, -1])
    yield case("rank1_min", S, [], [-1, -1], [], [], OK, [.5, .5])
    yield case("rank1_unbounded", S, [], [-1, 1], [], [], DI, [1, -1])
    yield case("rank1_capped", S, [[1, -1]], [-1, 1], [-inf], [2], OK, [1, -1], [1])
    for b in (2, 3):
        answer = (OK, [0, 1], [0, 0]) if b == 2 else (PI, [1, -.5])
        yield case(f"singular_repeat_{b}", np.diag([1, 0]), [[1, 1], [2, 2]], [0, 0],
                   [1, b], [1, b], *answer)
    yield case("box_conflict", I, [[1, 0], [-2, 0]], [0, 0], [3, -4], [inf, inf], PI, [-1, -.5])
    yield case("box_unbounded", np.diag([1, 0]), [[1, 0]], [0, -1], [-1], [1], DI, [0, 1])
    yield case("zero_row", M, [[0, 0]], [0, 0], [1], [2], PI, [-1])
    yield case("plain_lp", Z, [[1, 1], [1, 0], [0, 1]], [-1, -2],
               [-inf, 0, 0], [1, inf, inf], OK, [0, 1], [2, -1, 0])
    for k in (-12, -9, -6, -4, -3, -2, 0, 3, 6, 9, 12):
        v = F(10.**k)
        yield case(f"scaled_eq_{k}", I, [[v, v]], [0, 0], [1], [1], OK,
                   [1/(2*v)]*2, [-1/(2*v*v)])
        yield case(f"scaled_pd_{k}", float(v)*M, [], [-1, -1], [], [], OK, [1/(3*v)]*2)
    for k in (4, 7, 10, 12, 13):
        v = 2.**-k
        yield case(f"near_eq_{k}", I, [[1, 1], [1, 1+v]], [0, 0], [0, v], [0, v],
                   OK, [-1, 1], [1+2/v, -2/v])
    for k in (4, 8, 12, 18, 26, 34, 42, 50):
        v = 2.**-k
        yield case(f"near_pd_{k}", S+v*I, [], [-1, 1], [], [], OK, [1/v, -1/v])
    for k in (4, 7, 10, 13):
        v = 10.**-k
        yield case(f"conflict_{k}", I, S, [0, 0], [0, v], [0, v], PI, [1, -1])
    rng = np.random.default_rng(972126)
    for j in range(12):
        n = 3 + j % 5
        m = n + 1
        H = rng.integers(-3, 4, size=(n if j % 2 else n-1, n)).astype(float)
        P = H.T@H + (np.eye(n) if j % 2 else 0)
        x = rng.integers(-3, 4, size=n).astype(float)
        A = rng.integers(-3, 4, size=(m, n)).astype(float)
        y = rng.integers(-2, 3, size=m).astype(float)
        b = A@x
        l, u = b - (y > 0), b + (y < 0)
        if j % 3 == 0:
            l[0] = u[0] = b[0]
        yield case(f"planted_{j}", P, A, -(P@x + A.T@y), l, u, OK, x, y)


def cancellation(a, b):
    # Without the equalities, project -q onto the halfspace. With them all
    # variables coincide, so the tiny middle term alone bounds the LP.
    a, b = F(a), F(b)
    A = [[a, b, -a], [1, 0, -1], [1, -1, 0]]
    return case(f"ray_{float(a):g}_{float(b):g}", np.zeros((3, 3)), A, [-1]*3, [-inf, 0, 0], [0]*3,
                OK, [0]*3, [3/b, -3*a/b-1, 2])


def projected(a, b, target):
    a, b, target = F(a), F(b), F(target)
    y = b/(2*a*a+1)
    return case(f"bound_{float(a):g}_{float(b):g}_{float(target):g}", np.eye(3), [[a, 1, -a]], [-target, -b, -target], [-inf], [0],
                OK, [target-a*y, b-y, target+a*y], [y])


def extreme():
    for k in (4, 8, 12, 15, 16, 17, 18, 19, 20, 22, 30, 80, 100, 125):
        yield projected(10.**k, 1, 1)
        yield cancellation(10.**k, 1)
    for a, b in ((1e8, 1.), (1e7, .005), (1e6, 1e-5), (1e5, 5e-7), (65536, 4e-7)):
        yield projected(a, b, a)
    for a, b in ((1e12, 1e-9), (1e9, 1e-12), (1e8, 1e-12), (1e6, 1e-15), (1., 1e-22)):
        yield cancellation(a, b)
    for k in (2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 31, 33):
        yield case(f"rank_null_{k}", [[1, k], [k, k*k]], [], [-k, 1], [], [], DI, [k, -1])
        yield case(f"conflict_rows_{k}", np.eye(2), [[1, 1], [k, k]], [0, 0],
                   [1, k+1], [1, k+1], PI, [k, -1])
        yield case(f"conflict_box_{k}", [[1]], [[1], [k]], [0], [2, -inf], [inf, k], PI, [-k, 1])


def updates(rng, singular):
    n, m = 5, 11
    H = rng.integers(-4, 5, size=(n-int(singular), n)).astype(float)
    P = H.T@H + (0 if singular else np.eye(n))
    A = rng.integers(-4, 5, size=(m, n)).astype(float)
    A[-2] = A[-1]
    for k in range(120):
        x = rng.integers(-2, 3, size=n).astype(float)
        b = A@x
        l, u, y = b-1, b+1, np.zeros(m)
        for i in range(m):
            kind = rng.integers(0, 6)
            if kind == 0:
                l[i] = u[i] = b[i]
                y[i] = rng.integers(-4, 5)
            elif kind == 1:
                l[i], y[i] = b[i], -1
            elif kind == 2:
                u[i], y[i] = b[i], 1
            else:
                if kind in (3, 4):
                    l[i] = -inf
                if kind in (3, 5):
                    u[i] = inf
        q = -P@x - A.T@y
        if k % 10 == 9:
            l[-2:] = u[-2:] = [1, 2]
            yield case(f"conflict_{k}", P, A, q, l, u, PI, [0]*(m-2)+[1, -1])
        else:
            yield case(f"planted_{k}", P, A, q, l, u, OK, x, y)


def suite():
    rng = np.random.default_rng(7213507)
    return {"core": list(core()), "extreme": list(extreme()),
            "updates_pd": list(updates(rng, False)), "updates_psd": list(updates(rng, True))}
