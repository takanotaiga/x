"""Independent exact checks on the original binary64 problem, including offset."""
from fractions import Fraction as F
from math import isfinite

TOL = F(1, 10**6)


def dyadic(v):
    return F(float(v))


def sparse(matrix):
    return [[(int(matrix.indices[t]), dyadic(matrix.data[t]))
             for t in range(matrix.indptr[i], matrix.indptr[i+1])]
            for i in range(matrix.shape[0])]


def product(rows, x):
    return [sum((v*x[j] for j, v in row), F()) for row in rows]


def divide(a, b):
    q, r = divmod(a, b)
    if r:
        raise ArithmeticError("inexact integer elimination")
    return q


class PSD:
    """Symmetric fraction-free elimination. None is a genuine zero pivot."""
    def __init__(self, rows):
        self.pivots = []
        self.valid = True
        n = len(rows)
        self.den = max((v.denominator for row in rows for j, v in row), default=1)
        h = [[0]*n for _ in range(n)]
        for i, row in enumerate(rows):
            for j, v in row:
                h[i][j] = v.numerator*divide(self.den, v.denominator)
        if h != [list(col) for col in zip(*h)]:
            raise ValueError("nonsymmetric P")
        prev = 1
        for k in range(n):
            a = h[k][k]
            col = h[k][k+1:]
            if a < 0 or (a == 0 and any(col)):
                self.valid = False
                return
            if not a:
                self.pivots.append(None)
                continue
            self.pivots.append((prev, a, col))
            for i in range(k+1, n):
                b = h[k][i]
                for j in range(i, n):
                    h[i][j] = divide(a*h[i][j]-b*h[k][j], prev)
            prev = a

    def correction(self, g):
        # At each step the true scaled Schur pivot is a/prev and the
        # transformed RHS is b[k]/prev. No need to form P inverse.
        if not self.valid or len(g) != len(self.pivots):
            raise ValueError("invalid PSD correction")
        den = max(v.denominator for v in g)
        b = [v.numerator*divide(den, v.denominator) for v in g]
        value = F()
        for k, pivot in enumerate(self.pivots):
            if pivot is None:
                if b[k]:
                    return None  # g outside range(P)
                continue
            prev, a, col = pivot
            value += F(b[k]**2, a*prev)
            for i, c in enumerate(col, k+1):
                b[i] = divide(a*b[i]-c*b[k], prev)
        return value*self.den/(2*den**2)


class Audit:
    def __init__(self, case):
        p, a, q, l, u, c, self.ref = case
        self.p, self.a = sparse(p), sparse(a)
        self.psd = PSD(self.p)
        self.q, self.c = list(map(dyadic, q)), dyadic(c)
        self.l = [dyadic(v) if isfinite(v) else None for v in l]
        self.u = [dyadic(v) if isfinite(v) else None for v in u]

    def box(self, x, g):
        correction = F()
        for j, h in enumerate(g):
            if not h:
                continue
            terms = []
            for row, lo, hi in zip(self.a, self.l, self.u):
                if len(row) == 1 and row[0][0] == j:
                    coeff = row[0][1]
                    b = lo if coeff*h > 0 else hi
                    if b is not None:
                        terms.append(h*(x[j]-b/coeff))
            if not terms:
                return None
            correction += min(terms)
        return correction

    def check(self, x, y):
        if len(x) != len(self.q) or len(y) != len(self.a) or not self.psd.valid:
            raise ValueError("wrong output dimension or missing PSD")
        if not all(isinstance(v, F) for v in x+y):
            raise ValueError("expected exact finite outputs")
        px, z = product(self.p, x), product(self.a, x)
        f = self.c+sum(t*(p/2+q) for t, p, q in zip(x, px, self.q))
        at = [F()]*len(x)
        primal = normal = slack = comp = F()
        missing = False
        for row, lo, hi, v, t in zip(self.a, self.l, self.u, z, y):
            proj = v+t
            if lo is not None:
                primal = max(primal, lo-v)
                proj = max(lo, proj)
            if hi is not None:
                primal = max(primal, v-hi)
                proj = min(hi, proj)
            normal = max(normal, abs(v-proj))
            if not t:
                continue
            for j, w in row:
                at[j] += w*t
            b = hi if t > 0 else lo
            if b is None:
                missing = True
                continue
            slack += t*(b-v)
            comp = max(comp, abs(t*(b-v))/(1+abs(t)))
        g = [a+b+c for a, b, c in zip(px, self.q, at)]
        dual = max(abs(h)/(1+max(abs(a), abs(b), abs(c)))
                   for h, a, b, c in zip(g, px, self.q, at))
        tests = dict(primal=primal, normal=normal, complement=comp, stationarity=dual)
        failed = [k for k, v in tests.items() if v > TOL]
        if missing:
            failed.append("missing_endpoint")
        numeric = not failed
        if primal:
            failed.append("not_exactly_feasible")
        interval = None
        via = None
        if not primal and not missing:
            bounds = {"singleton": self.box(x, g), "range": self.psd.correction(g)}
            best = [(v, k) for k, v in bounds.items() if v is not None]
            if not best:
                failed.append("no_lower")
            else:
                correction, via = min(best)
                gap = slack+correction
                if gap < 0:
                    raise ArithmeticError("negative gap")
                interval = gap/(1+max(0, f-gap, -f))
                if interval > TOL:
                    failed.append("wide")
        error = abs(f-self.ref)/(1+abs(self.ref))
        return dict(pass_all=not failed, numeric=numeric, failed=failed,
                    exact_feasible=not primal, exact_kkt=not (primal or missing or comp or dual),
                    via=via, width=None if interval is None else float(interval),
                    errors={k: None if k == "complement" and missing else float(v)
                            for k, v in tests.items()}, table_agrees=error <= TOL,
                    table_error=float(error), objective=float(f))
