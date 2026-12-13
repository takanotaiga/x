"""Exact dyadic residuals and a rational objective interval, independent of solver."""
from fractions import Fraction as F
import numpy as np
from lateral_cases import N

GATE = F(1, 10**6)
METRICS = ('primal', 'normal', 'complement', 'stationarity', 'width')


def ratios(a):
    return [float(z).as_integer_ratio() for z in a.flat]


def scale(a, d):
    return np.array([v * (d//w) for v, w in a], dtype=object)


def forward(x):
    return np.concatenate((x, x[:1], np.diff(x)))


def transpose(y):
    return y[:N] + y[N:] - np.concatenate((y[N+1:], [0]))


class Audit:
    def __init__(self, frame):
        P, q, A, l, u = frame
        I = np.eye(N)
        assert np.array_equal(A, np.vstack((I, I - np.eye(N, k=-1))))
        assert np.array_equal(P, P.T)
        # Cholesky is only a proposal. Verify its residual with integer arithmetic:
        # P = L L' + .5 I + E, symmetric E with ||E||_inf <= .25.
        L = np.linalg.cholesky(P - .5*I)
        center = np.full(N, (l[N]+u[N])*.5)
        a = list(map(ratios, (P, q, l, u, L, center)))
        d = self.d = max(4, max(w for z in a for v, w in z))
        p, self.q, self.l, self.u, b, self.c = [scale(z, d) for z in a]
        self.p = p.reshape(N, N)
        b = b.reshape(N, N)
        e = self.p*d - (b @ b.T) - (d*d//2)*np.eye(N, dtype=object)
        assert 4*max(np.sum(abs(e), axis=1)) <= d*d
        assert all(self.l < forward(self.c)) and all(self.u > forward(self.c))
        self.cache = {}

    def check(self, x, y):
        if x.shape != (N,) or y.shape != (2*N,) or not (
                np.isfinite(x).all() and np.isfinite(y).all()):
            return 'invalid', None
        key = x.tobytes(), y.tobytes()
        if key not in self.cache:
            self.cache[key] = self._verify(x, y)
        return self.cache[key]

    def _verify(self, x, y):
        d = self.d
        xs, ys = ratios(x), ratios(y)
        t = max(d, max(w for v, w in xs+ys))
        x, y = scale(xs, t), scale(ys, t)
        l, u, center = [z*(t//d) for z in (self.l, self.u, self.c)]
        z, at = forward(x), transpose(y)*d
        px, q = self.p @ x, self.q*t
        r = px + q + at
        violation = np.maximum(z-u, l-z)
        b = np.where(y >= 0, u, l)
        comp = y*(z-b)
        primal = F(max(0, max(violation)), t)
        normal = F(max(abs(z - np.minimum(u, np.maximum(l, z+y)))), t)
        complement = max(F(abs(a), t*(t+abs(v))) for a, v in zip(comp, y))
        dual = max(F(abs(a), t*d + max(abs(v), abs(w), abs(j)))
                   for a, v, w, j in zip(r, px, q, at))

        # Lower: Lagrangian evaluated at x minus ||gradient||^2 / (2*mu).
        f = x @ (px + 2*q)
        lower = F(d*f + 2*d*d*sum(comp) - 4*(r @ r), 2*d*d*t*t)
        # Upper: smallest retraction toward a strictly feasible center.
        alpha = F(0)
        if primal:
            cz = forward(center)
            alpha = max(F(v, abs(z[i]-cz[i])) for i, v in enumerate(violation) if v > 0)
        n, m = alpha.numerator, alpha.denominator
        h = (m-n)*x + n*center
        hz = forward(h)
        assert all(l*m <= hz) and all(hz <= u*m)
        upper = F(h @ ((self.p @ h) + 2*m*q), 2*d*t*t*m*m)
        assert upper >= lower
        width = (upper-lower) / (1+max(abs(upper), abs(lower)))
        vals = primal, normal, complement, dual, width
        failed = '+'.join(k for k, v in zip(METRICS, vals) if v > GATE)
        return failed or 'ok', tuple(map(float, vals))


def selftest():
    from lateral_cases import build
    v = np.full(N, 8.)
    zeros = np.zeros(N)
    frame = build(v, zeros, zeros, np.zeros(3), 0., 0.)
    audit = Audit(frame)
    assert audit.check(zeros, np.zeros(2*N))[0] == 'ok'
    assert 'primal' in audit.check(np.ones(N), np.zeros(2*N))[0]
    assert 'normal' in audit.check(zeros, np.ones(2*N))[0]
    # Both signs, nonzero objective/dual, and a nontrivial exact retraction.
    for sign in (1., -1.):
        _, _, a, l, u = frame
        l, u = l.copy(), u.copy()
        l[:N], u[:N] = -.25, .25
        l[N:], u[N:] = -1., 1.
        trial = Audit((np.eye(N), np.full(N, -sign), a, l, u))
        y = np.r_[np.full(N, sign*.75), zeros]
        x = np.full(N, sign*.25)
        assert trial.check(x, y) == ('ok', (0.,)*5)
        assert 'complement' in trial.check(x, -y)[0]
        failed, vals = trial.check(1.00000001*x, y)
        assert failed == 'ok' and 0 < vals[4] < 1e-13


if __name__ == '__main__':
    selftest()
    print('exact audit checks passed')
