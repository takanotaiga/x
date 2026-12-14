"""Population and eligibility. No executable code from the archive is loaded."""
from fractions import Fraction as F
from hashlib import sha256
from io import BytesIO
import json
from pathlib import Path
from zipfile import ZipFile

import numpy as np
from scipy.io import loadmat

from exact import Audit

REV = "afa738d9a66aca7f5ae223034c72f2e9c6866aff"
TABLE = "cde81a616bbcb6379190ce845295be034c6676ca247e4484d5d8b7ead0daf4ce"


def problems(source):
    raw = (source/"00README.QP").read_bytes()
    if sha256(raw).hexdigest() != TABLE:
        raise ValueError("unrecognized table")
    refs = {}
    for line in raw.decode("latin1").splitlines():
        f = line.split()
        if len(f) == 7 and f[1].isdigit() and f[2].isdigit():
            refs[f[0].upper()] = F(f[-1])
    with ZipFile(source/"mm.zip") as archive:
        paths = sorted(p for p in archive.namelist() if p.endswith(".mat"))
        if archive.comment.decode() != REV or len(paths) != 138 or len(refs) != 138:
            raise ValueError("unexpected population")
        for path in paths:
            name = Path(path).stem
            ref = refs.pop(name.replace("_", ""))
            raw = archive.read(path)
            d = loadmat(BytesIO(raw), spmatrix=True)
            n, m = int(d["n"].item()), int(d["m"].item())
            p, a = (d[k].astype(np.float64).tocsr() for k in ("P", "A"))
            q, l, u = (d[k].astype(np.float64).ravel() for k in ("q", "l", "u"))
            c = float(d["r"].item())
            if (p.shape != (n, n) or a.shape != (m, n) or len(q) != n or
                    len(l) != m or len(u) != m or n < 1 or (p != p.T).nnz):
                raise ValueError("bad dimensions or symmetry: "+name)
            l[l < -9e19], u[u > 9e19] = -np.inf, np.inf
            if not ((l <= u).all() and (l < np.inf).all() and (u > -np.inf).all()):
                raise ValueError("bad endpoints: "+name)
            keep = np.isfinite(l) | np.isfinite(u)
            a, l, u = a[keep].tocsr(), l[keep], u[keep]
            for mat in (p, a):
                mat.sum_duplicates()
                mat.eliminate_zeros()
                mat.sort_indices()
                if not mat.has_canonical_format:
                    raise ValueError("noncanonical CSR")
            if not all(np.isfinite(v).all() for v in (p.data, a.data, q, c)):
                raise ValueError("nonfinite coefficient: "+name)
            meta = dict(name=name, n=n, m=len(l), free=m-len(l), mat=sha256(raw).hexdigest())
            yield meta, (p, a, q, l, u, c, ref)


def graph_format(case):
    _, a, q, l, u, _, _ = case
    n, m = len(q), len(l)
    gates = []
    if not n <= m <= 288:
        gates.append("rows")
    count = np.diff(a.indptr)
    if ((count < 1) | (count > 8)).any():
        gates.append("width")
    if not (np.isfinite(l).all() and np.isfinite(u).all()):
        gates.append("one_sided")
    if (count[l == u] != 2).any():
        gates.append("equality")
    box = {}
    for i in range(m):
        k = a.indptr[i]
        if count[i] == 1 and a.data[k] == 1 and l[i] < u[i] and np.isfinite([l[i], u[i]]).all():
            box.setdefault(int(a.indices[k]), i)
    if len(box) != n:
        gates.append("boxes")
    return gates, list(map(box.get, range(n)))


def screen(meta, case):
    n, m = meta["n"], meta["m"]
    if n > 96 or m > 2048:
        return dict(meta, domain="size"), None
    audit = Audit(case)
    if not audit.psd.valid:
        return dict(meta, domain="not_psd"), None
    _, a, _, l, u, _, _ = case
    gates, _ = graph_format(case)
    return dict(meta, domain="small_psd", eq=int((l == u).sum()),
                oneway=int((~np.isfinite(l) | ~np.isfinite(u)).sum()),
                max_row=int(np.diff(a.indptr).max(initial=0)), graph_gates=gates,
                face=n <= 64 and m <= 192, curvature=n <= 64), audit


if __name__ == "__main__":
    import sys
    for meta, case in problems(Path(sys.argv[1])):
        print(json.dumps(screen(meta, case)[0], sort_keys=True))
