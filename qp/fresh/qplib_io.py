"""Read only the registered continuous convex, linearly constrained .qplib subset."""
from array import array
import csv
from decimal import Decimal as D, Inexact, localcontext
from functools import lru_cache
from hashlib import sha256
from pathlib import Path

HERE = Path(__file__).resolve().parent
PLAN = "845758b0ec40bae522d9d25b5b801d261f4770614826313ba3ffd96482db837b"
TABLE = "cbca708d6c012451cc75b15a747bf0c6c9a73ab28f1ed7c0fd69ab884dd39e2c"
HEADER = "eebc1def6fd38ffcddedec3718908274dc6deb6080131afbfbf3a181be8c9024"
INPUTS = "2a55d8e8973e4518d2b82a06cddeed7b4306274fe158cccf13d9354581611592"
ZERO = D(0)
HALF = D(".5")


def digest(path):
    with Path(path).open("rb") as f:
        h = sha256()
        for data in iter(lambda: f.read(1024*1024), b""):
            h.update(data)
    return h.hexdigest()


def inventory():
    if digest(HERE/"PLAN.md") != PLAN or digest(HERE/"qplib.csv") != TABLE:
        raise ValueError("changed protocol or eligibility")
    with (HERE/"qplib.csv").open() as f:
        rows = [r for r in csv.DictReader(f) if r["status"] == "eligible"]
    if len(rows) != 14:
        raise ValueError("unexpected selection")
    return rows


def manifest():
    if digest(HERE/"inputs.csv") != INPUTS:
        raise ValueError("unrecognized input manifest")
    with (HERE/"inputs.csv").open() as f:
        entries = list(csv.DictReader(f))
    if [(r["id"], r["format"]) for r in entries] != [
            (r["id"], suffix) for r in inventory() for suffix in ("qplib", "sol")]:
        raise ValueError("incomplete input manifest")
    return entries


def input_file(root, name, suffix):
    entry, = [r for r in manifest() if r["id"] == name and r["format"] == suffix]
    path = Path(root)/(name+"."+suffix)
    if path.stat().st_size != int(entry["bytes"]) or digest(path) != entry["sha256"]:
        raise ValueError("source drift: "+path.name)
    return path


@lru_cache(maxsize=8192)
def number(token):
    val = D(token)
    if not val.is_finite():
        raise ValueError("nonfinite token")
    return val


def index(token, limit):
    value = int(token)
    if not 1 <= value <= limit:
        raise ValueError("invalid index")
    return value-1


def fields(file):
    for line in file:
        values = line.partition("#")[0].split()
        if values:
            yield values


def scalar(it):
    value, = next(it)
    return value


def vec(it, length):
    result = [number(scalar(it))]*length
    count = int(scalar(it))
    if not 0 <= count <= length:
        raise ValueError("invalid vector count")
    seen = bytearray(length)
    for _ in range(count):
        k, val = next(it)
        j = index(k, length)
        if seen[j]:
            raise ValueError("duplicate override")
        seen[j] = 1
        result[j] = number(val)
    return result


def bounds(it, length, infinity):
    lo, hi = vec(it, length), vec(it, length)
    for j, (l, u) in enumerate(zip(lo, hi)):
        if l > u or l >= infinity or u <= -infinity:
            raise ValueError("empty interval")
        if l <= -infinity:
            lo[j] = None
        if u >= infinity:
            hi[j] = None
    return lo, hi


class Entries:
    def __init__(self, it, m, n, expected, triangular=False):
        self.i, self.j, self.value = array("i"), array("i"), []
        count = int(scalar(it)) if it is not None else 0
        if count != expected:
            raise ValueError("entry count disagrees with QPLIB metadata")
        for _ in range(count):
            r, c, value = next(it)
            i, j = index(r, m), index(c, n)
            if triangular and i < j:
                raise ValueError("expected lower triangle")
            self.i.append(i)
            self.j.append(j)
            self.value.append(number(value))

    def __iter__(self):
        return zip(self.i, self.j, self.value)

    def csr(self, m, n):
        import numpy as np
        import scipy.sparse as sp
        v = np.fromiter(self.value, dtype=np.float64, count=len(self.value))
        a = sp.csr_matrix((v, (np.asarray(self.i), np.asarray(self.j))), shape=(m, n))
        if a.nnz != len(self.value):
            raise ValueError("duplicate sparse entry")
        a.sort_indices()
        return a


def point(file, n):
    # objvar occupies the first slot in the GAMS solution format.
    # x2 denotes the first QP variable; absent coordinates are zero.
    v = [ZERO]*n
    seen = bytearray(n)
    obj = None
    for key, value in fields(file):
        if key == "objvar" and obj is None:
            obj = number(value)
            continue
        if not key.startswith("x"):
            raise ValueError("unknown point key")
        i = index(int(key[1:])-1, n)
        if seen[i]:
            raise ValueError("duplicate point key")
        seen[i] = 1
        v[i] = number(value)
    if obj is None and not any(seen):
        return v, None
    if obj is None:
        raise ValueError("missing point objective")
    return v, obj


class Problem:
    def __init__(self, file, row):
        it = fields(file)
        self.row = row
        name, kind, sense = scalar(it), scalar(it), scalar(it)
        if ((name, kind, sense) != (row["id"], row["type"], "minimize") or
                kind not in ("CCB", "CCL", "DCL")):
            raise ValueError("unexpected QPLIB header")
        n = self.n = int(scalar(it))
        m = self.m = int(scalar(it)) if kind.endswith("L") else 0
        if (n, m) != (int(row["n"]), int(row["m"])):
            raise ValueError("incorrect model dimensions")
        self.h = Entries(it, n, n, int(row["lower_hessian_nnz"]), triangular=True)
        self.q = vec(it, n)
        self.c = number(scalar(it))
        self.a = Entries(it if m else None, m, n, int(row["jacobian_nnz"]))
        infinity = number(scalar(it))
        if infinity <= ZERO:
            raise ValueError("invalid infinity")
        self.l, self.u = bounds(it, m, infinity) if m else ([], [])
        self.bl, self.bu = bounds(it, n, infinity)
        self.bounded = [i for i, (l, u) in enumerate(zip(self.bl, self.bu))
                        if l is not None or u is not None]
        # Initial guesses and optional names do not enter any benchmark call.
        for length in ((n, m, n) if m else (n, n)):
            vec(it, length)
        for line in it:
            if line != ["0"]:
                raise ValueError("unsupported trailing name data")

    def arrays(self):
        import numpy as np
        import scipy.sparse as sp
        h = self.h.csr(self.n, self.n)
        # Published form is 0.5*x^T H x with only lower entries supplied.
        p = ((h+h.T)*.5).tocsr()
        p.sort_indices()
        b = np.asarray(self.bounded, dtype=np.int32)
        idx = np.arange(b.size, dtype=np.int32)
        box = sp.csr_matrix((np.ones(b.size), (idx, b)), shape=(b.size, self.n))
        a = sp.vstack((self.a.csr(self.m, self.n), box), format="csr")
        a.sort_indices()
        lower = self.l+[self.bl[i] for i in b]
        upper = self.u+[self.bu[i] for i in b]
        l = np.array([-np.inf if v is None else float(v) for v in lower])
        u = np.array([np.inf if v is None else float(v) for v in upper])
        q = np.asarray(self.q, dtype=np.float64)
        if not all(np.isfinite(d).all() for d in (p.data, a.data, q, float(self.c))):
            raise ValueError("nonfinite matrix or coefficient")
        return p, a, (q, l, u, float(self.c), 0.)

    def check(self, x, y=None):
        """Exact decimal evaluation; trap, rather than silently round, any inexact operation."""
        with localcontext() as ctx:
            ctx.prec = 5000
            ctx.traps[Inexact] = True
            if len(x) != self.n:
                raise ValueError("wrong x shape")
            ax = [ZERO]*self.m
            for i, j, a in self.a:
                ax[i] += a*x[j]
            violation = ZERO
            for values, lower, upper in ((ax, self.l, self.u), (x, self.bl, self.bu)):
                for t, lo, hi in zip(values, lower, upper, strict=True):
                    if lo is not None and t < lo:
                        violation = max(violation, lo-t)
                    if hi is not None and t > hi:
                        violation = max(violation, t-hi)
            quadratic = ZERO
            residual = list(self.q) if y is not None else None
            for i, j, v in self.h:
                h = v*HALF
                quadratic += x[i]*x[j]*h
                if residual is not None:
                    residual[i] += x[j]*h
                    residual[j] += x[i]*h
            value = quadratic+self.c+sum((v*t for v, t in zip(self.q, x)), ZERO)
            if y is None:
                return value, violation, None
            if len(y) != self.m+len(self.bounded):
                raise ValueError("wrong y shape")
            lb = self.c-quadratic
            for i, j, a in self.a:
                residual[j] += a*y[i]
            for k, i in enumerate(self.bounded):
                residual[i] += y[self.m+k]
            for i, v in enumerate(y):
                if not v:
                    continue
                if i < self.m:
                    bound = self.u[i] if v > ZERO else self.l[i]
                else:
                    j = self.bounded[i-self.m]
                    bound = self.bu[j] if v > ZERO else self.bl[j]
                if bound is None:
                    return value, violation, None
                lb -= v*bound
            for r, lo, hi in zip(residual, self.bl, self.bu):
                if not r:
                    continue
                bound = lo if r > ZERO else hi
                if bound is None:
                    return value, violation, None
                lb += r*bound
            return value, violation, lb

    def reference(self, file):
        x, published = point(file, self.n)
        value, violation, _ = self.check(x)
        table = number(self.row["point_objective"])
        with localcontext() as ctx:
            ctx.prec = 100
            table_error = float(abs(value-table)/(1+abs(table)))
            sol_error = None if published is None else float(abs(value-published)/(1+abs(published)))
        return dict(objective=float(value), exactly_feasible=not violation,
                    max_violation=float(violation), table_error=table_error,
                    sol_error=sol_error, source="constructed_zero_empty_file_no_published_point" if published is None else "sol",
                    bounded_variables=len(self.bounded)), (
                        None if violation else value)
