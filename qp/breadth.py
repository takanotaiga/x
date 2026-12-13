"""Broad planted families to exercise dense and mixed sparse settings."""
import functools
import numpy as np
from scipy import sparse as sp
import structure as harness
from compare import run_piqp, run_proxqp, check

PRESETS = {
    "gram": (96,256,512),
    "equality": (96,256,512),
    "correlated": (96,256,512),
    "portfolio": (96,256,512),
    "boxed": (96,256,512),
    "thin": (96,256,512),
}


def fixture(kind,n,seed,steps):
    rng = np.random.default_rng(seed)
    eye = sp.eye(n,format="csr")
    if kind in ("gram","equality","correlated"):
        gram = rng.standard_normal((n,n))/np.sqrt(n)
        p = (1. if kind!="correlated" else .001)*eye + sp.csr_matrix(gram.T@gram)
        a = sp.csr_matrix(rng.standard_normal((n//2,n))/np.sqrt(n))
        ne = n//2 if kind=="equality" else n//8
    elif kind=="portfolio":
        # Strictly convex long-only portfolio: positive idiosyncratic
        # variances, dense factor covariance, one budget equality.
        k = max(n//10,2)
        loadings = rng.standard_normal((k,n))/np.sqrt(n)
        p = sp.diags(rng.uniform(.05,.25,n))+sp.csr_matrix(loadings.T@loadings)
        a = sp.vstack([np.ones((1,n)),eye],format="csr")
        ne = 1
    elif kind=="boxed":
        gram = rng.standard_normal((n,n))/np.sqrt(n)
        p = .75*eye+sp.csr_matrix(gram.T@gram)
        a = eye
        ne = 0
    elif kind=="thin":
        p = sp.diags(rng.uniform(.4,2.5,n))
        a = sp.csr_matrix(rng.standard_normal((n//4,n))/np.sqrt(n))
        ne = n//16
    else:
        raise ValueError(kind)
    p,a = p.tocsr(),a.tocsr()
    for mat in (p,a):
        mat.sum_duplicates()
        mat.eliminate_zeros()
        mat.sort_indices()
    m = a.shape[0]
    eq = np.arange(m)<ne
    x0 = rng.standard_normal(n)
    dx = rng.standard_normal(n)
    y0 = rng.uniform(-.5,.5,m)
    samples = []
    for k in range(steps):
        x = x0+.2*np.sin(k*1.2)*dx
        y = y0*(1+.1*np.sin(.7*k))
        if kind=="portfolio":
            x = np.maximum(x0+.3*np.sin(k*1.2+dx)-.2,0.)
            x /= x.sum()
            lo = np.r_[1.,np.zeros(n)]
            hi = np.r_[1.,np.full(n,np.inf)]
            y[1:] = np.where(x>0.,0.,-abs(y[1:])*.05)
        elif kind=="boxed":
            drive = x0+.5*np.sin(k*.9+dx)
            x = np.clip(drive,-1.,1.)
            y = drive-x
            lo,hi = -np.ones(n),np.ones(n)
        else:
            y[(~eq)&((np.arange(m)+k)%5>=2)] = 0.
            b = a@x
            lo,hi = b-(~eq & (y>=0)), b+(~eq & (y<=0))
        q = -(p@x+a.T@y)
        sample = q,lo,hi,x,y
        assert max(check(p,a,sample,x,y)) < 1e-11
        samples.append(sample)
    return p,a,samples


if __name__ == "__main__":
    harness.main(PRESETS,fixture,
       {"piqp_dense":functools.partial(run_piqp,dense=True),
        "proxqp_dense":functools.partial(run_proxqp,dense=True)})
