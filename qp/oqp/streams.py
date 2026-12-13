"""Data-only loader for the four frozen OQP streams, plus synthetic tests."""
import csv
from hashlib import sha1, sha256
from io import BytesIO
from pathlib import Path

HERE = Path(__file__).resolve().parent
REVISION = "2a576ab7f5761918b66b726f55097855b73ee54b"
MANIFEST = "5bc744c8ae02cac163495b47b3f089798ebcedb6e3849e9bd0084ae4e98adb1d"
PLAN = "c5bb40d5dde42c89649c44c26d14db7c9f61a2563028a49a2cd9953449c6120d"
HEADER = "5c7f09ce1db3217215fb3eae6ac1126cf835eebef0f3b8cdec91ef30a43f1230"
SHAPES = dict(chain80=(101, 240, 0), chain80w=(101, 240, 709),
              crane=(921, 57, 160), diesel=(600, 20, 20))
TOY = dict(box=(5, 2, 0), mixed=(6, 2, 1), shifted=(7, 2, 1), repeated=(8, 2, 1))
SOLVERS = ("xqp", "osqp", "piqp", "proxqp")
PHASES = ("cold", "ordered")
REPEATS, TOL, GATE = 3, 1e-7, 1e-6


def digest(path):
    return sha256(Path(path).read_bytes()).hexdigest()


def manifest():
    if digest(HERE/"files.csv") != MANIFEST or digest(HERE/"PLAN.md") != PLAN:
        raise ValueError("unrecognized protocol")
    with (HERE/"files.csv").open() as f:
        return {(r["sequence"], r["file"]): (int(r["bytes"]), r["git_blob_sha1"])
                for r in csv.DictReader(f)}


def blob(data):
    return len(data), sha1(f"blob {len(data)}\0".encode()+data).hexdigest()


def toy_files(name, shape):
    """Small variable bounds or mixed constraints with analytically known optima."""
    import numpy as np
    rows, n, m = shape
    p = np.array([[2., .25], [.25, 1.]])
    a = np.array([[1., -1.]])[:m]
    low = np.tile([-1., -.5], (rows, 1))
    up = np.tile([1., .5], (rows, 1))
    low[:, 0] -= np.arange(rows) % 2 * .125
    if name == "repeated":
        low[:, 0] = -1.
    x = np.zeros((rows, n))
    x[:, 0] = low[:, 0]
    x[:, 1] = .125
    y = np.zeros((rows, n+m))
    y[:, 0] = -.25
    if m:
        y[:, 2] = -.5
    g = -(x@p + y[:, :n] + y[:, n:]@a)
    value = (x*(.5*x@p + g)).sum(axis=1)
    files = dict(dims=[rows, n, m, 0], H=p, g=g, lb=low, ub=up, x_opt=x,
                 y_opt=y, obj_opt=value)
    if m:
        files.update(A=a, lbA=x@a.T, ubA=np.full((rows, m), 1e20))
    out = {}
    for key, array in files.items():
        f = BytesIO()
        np.savetxt(f, array, fmt="%d" if key == "dims" else "%.16e")
        out[key+".oqp"] = f.getvalue()
    return out


def read(root, name, shape, toy=False):
    import numpy as np
    import scipy.sparse as sp
    rows, n, m = shape
    if toy:
        source = toy_files(name, shape)
        expected = {k: blob(v) for k, v in source.items()}
    else:
        expected = {k: v for (group, k), v in manifest().items() if group == name}
    consumed = set()

    def array(label, height, width=1):
        key = label+".oqp"
        raw = source[key] if toy else (root/name/key).read_bytes()
        if blob(raw) != expected[key]:
            raise ValueError(f"unrecognized Git blob: {name}/{key}")
        consumed.add(key)
        data = np.loadtxt(BytesIO(raw), dtype=np.float64, ndmin=2)
        if data.size != height*width or not np.isfinite(data).all():
            raise ValueError(f"invalid count or value in {name}/{key}")
        if data.shape != (height, width) and 1 not in data.shape:
            raise ValueError(f"unexpected orientation for {name}/{key}")
        return np.ascontiguousarray(data.reshape(height, width))

    if tuple(array("dims", 4).ravel()) != (rows, n, m, 0):
        raise ValueError("dimensions changed")
    h = array("H", n, n)
    skew = float(np.abs(h-h.T).max()/(1+np.abs(h).max()))
    if skew > 1e-12:
        raise ValueError("not a symmetric Hessian to roundoff")
    # The skew part contributes zero to z^T H z. Use one shared symmetric P.
    p = sp.csr_matrix(.5*(h+h.T))
    a = sp.eye(n, format="csr")
    q, l, u = (array(k, rows, n) for k in ("g", "lb", "ub"))
    if m:
        a = sp.vstack([a, sp.csr_matrix(array("A", m, n))], format="csr")
        l = np.column_stack([l, array("lbA", rows, m)])
        u = np.column_stack([u, array("ubA", rows, m)])
    if np.any(l > u) or np.any(l > 9e19) or np.any(u < -9e19):
        raise ValueError("invalid interval")
    l[l < -9e19] = -np.inf
    u[u > 9e19] = np.inf
    if np.any((l == u) != (l[0] == u[0])):
        raise ValueError("constraint type changes between rows")
    xref = array("x_opt", rows, n)
    array("y_opt", rows, n+m)  # Integrity and dimensions only.
    obj = array("obj_opt", rows).ravel()
    if consumed != set(expected):
        raise ValueError("incomplete data inventory")

    # Never pass references into a solver. The last two fields are inert
    # placeholders to satisfy the common adapter's vector-update API.
    samples = [(q[i], l[i], u[i], 0., None) for i in range(rows)]
    refchecks = []
    for (g, lo, hi, _, _), xr, val in zip(samples, xref, obj, strict=True):
        ax = a@xr
        resid = np.abs(ax-np.clip(ax, lo, hi)).max()/(1+np.abs(ax).max())
        error = abs(xr@(.5*(p@xr)+g)-val)/(1+abs(val))
        refchecks.append((float(resid), float(error)))
    ref = dict(skew=skew, n=n, m=m, rows=rows, p_nnz=p.nnz, a_nnz=a.nnz,
               max_primal=max(c[0] for c in refchecks), max_objective=max(c[1] for c in refchecks),
               disagreed=[i+1 for i, pair in enumerate(refchecks) if max(pair) > GATE])
    return p, a, samples, obj, ref


def groups(shapes):
    for phase in PHASES:
        for i, (name, (rows, _, _)) in enumerate(shapes.items()):
            j = i % len(SOLVERS)
            for tag in SOLVERS[j:]+SOLVERS[:j]:
                yield phase, name, tag, max(60, (rows+4)//5)
