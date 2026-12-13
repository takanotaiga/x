"""Deterministic convex sequences with independently known primal/dual optima."""
import numpy as np
from scipy import sparse as sp

SIZES = {
    "box": (64, 2048),
    "churn": (64, 512),
    "chain": (96, 1024),
    "control": (96, 768),
    "dense": (24, 96),
    "equalities": (24, 96),
    "graph": (48, 192),
    "semidefinite": (48, 192),
    "scaled": (48, 192),
}


def generate(name, n, seed, count):
    rng = np.random.default_rng(seed)
    eye = sp.eye(n, format="csr")
    diff = sp.diags([np.ones(n-1), -np.ones(n-1)], [0, 1], (n-1, n), format="csr")
    p = (eye + 0.3 * diff.T @ diff).tocsr()
    eq_count = 0
    if name == "box":
        p = sp.diags(rng.uniform(0.25, 4, n), format="csr")
        a = eye
    elif name == "churn":
        a = eye
    elif name == "chain":
        a = diff
    elif name == "control":
        # Scalar dynamics x[t+1] = .93*x[t] + u[t] + disturbance.
        # Interleaved states and controls keep the true graph width bounded.
        t = n // 2 - 1
        eq_count = t
        dyn = sp.csr_matrix((np.tile([-.93, -1., 1.], t),
                             2*np.repeat(np.arange(t), 3)+np.tile([0,1,2], t),
                             3*np.arange(t+1)), shape=(t,n))
        a = sp.vstack((dyn, eye[1::2]), format="csr")
    elif name in ("dense", "equalities"):
        b = rng.standard_normal((n,n)) / np.sqrt(n)
        p = sp.csr_matrix(np.eye(n) + b.T @ b)
        a = sp.csr_matrix(rng.standard_normal((n//2,n)) / np.sqrt(n))
        eq_count = n//2 if name == "equalities" else n//8
    elif name == "graph":
        idx = rng.integers(0, n, (n,3))
        a = sp.csr_matrix((rng.uniform(-1, 1, idx.size), idx.ravel(),
                           3*np.arange(n+1)), shape=(n,n))
        a.sum_duplicates()
        a = (a + 2*eye).tocsr()
    elif name == "semidefinite":
        p = (diff.T @ diff).tocsr()
        a = sp.vstack((eye[0],diff), format="csr")
        eq_count = 1
    elif name == "scaled":
        p = sp.diags(np.geomspace(1e-3, 1e3, n), format="csr")
        a = diff
    else:
        raise ValueError(name)
    for mat in (p,a):
        mat.eliminate_zeros()
        mat.sort_indices()
    m = a.shape[0]
    x0, dx = rng.uniform(-1,1,n), rng.uniform(-.04,.04,n)
    kind = rng.choice([-1,0,1], size=m, p=[.20,.60,.20])
    kind[:eq_count] = 2
    y0 = np.sign(kind) * rng.uniform(.1,.9,m)
    y0[:eq_count] = rng.uniform(-.6,.6,eq_count)
    left = rng.uniform(.45,1.5,m)
    right = rng.uniform(.45,1.5,m)
    left[(kind == -1) | (kind == 2)] = 0.
    right[(kind == 1) | (kind == 2)] = 0.
    left[(kind == 0) & (np.arange(m) % 4 == 1)] = np.inf
    right[(kind == 0) & (np.arange(m) % 4 == 2)] = np.inf
    samples = []
    for k in range(count):
        if name == "churn":
            # Shift through box faces: both entrants and exits at each update.
            drive = 1.4*x0 + .44*np.sin(.78*k + np.arange(n))
            x = np.clip(drive,-1,1)
            y = drive-x
            lo, hi = -np.ones(n), np.ones(n)
        else:
            x = x0 + np.sin(.55*k)*dx
            y = y0 * (1+.08*np.sin(.47*k))
            z = a @ x
            lo, hi = z-left, z+right
        q = -(p @ x + a.T @ y)
        samples.append((q,lo,hi,x,y))
    return p,a,samples
