"""Dyadic planted general sparse QPs with a distinct feasible witness."""
import numpy as np
from scipy import sparse as sp
from compare import check
from structure import main, differences

PRESETS = {
    "expander3": (256,1024,4096),
    "expander5": (256,1024,4096),
    "singular": (256,1024,4096),
    "linear": (256,1024,4096),
    "boxmix": (256,1024,4096),
    "ordered": (256,1024,4096),
}


def matrix(rng,n,m,width,ordered=False):
    base = np.arange(m)%n
    if ordered:
        return np.minimum(base,n-width)[:,None]+np.arange(width)
    cols = np.empty((m,width),dtype=int)
    cols[:,0] = base
    for j in range(1,width):
        cols[:,j] = rng.integers(0,n,m)
        bad = (cols[:,j,None]==cols[:,:j]).any(axis=1)
        while np.any(bad):
            cols[bad,j] = rng.integers(0,n,bad.sum())
            bad = (cols[:,j,None]==cols[:,:j]).any(axis=1)
    return cols


def generate(kind,n,seed,steps):
    rng = np.random.default_rng(seed)
    eye = sp.eye(n,format="csr")
    ordered = kind=="ordered"
    m = 2*n if kind=="linear" else n
    width = 3 if kind in ("expander3","ordered") else 5
    ne = n//4 if kind=="singular" else n//8
    if ordered:
        p = sp.diags(1.+rng.integers(1,17,n)/16.)
    elif kind=="linear":
        p = sp.csr_matrix((n,n))
    elif kind=="singular":
        idx = rng.permutation(n)
        b = differences(n,idx[::2],idx[1::2])
        p = b.T@b
    elif kind=="expander3":
        cols = matrix(rng,n,n,3)
        h = sp.csr_matrix((rng.integers(1,8,n*3)*rng.choice((-1.,1.),n*3)/8.,
                           cols.ravel(),3*np.arange(n+1)),shape=(n,n))
        p = h.T@h+.25*eye
    elif kind in ("expander5","boxmix"):
        links = np.arange(n)
        e = differences(n,links,(links+rng.integers(1,n,n))%n)
        chain = differences(n,links,(links+1)%n)
        p = chain.T@chain+.5*e.T@e+(.03125 if kind=="expander5" else .125)*eye
    else:
        raise ValueError(kind)
    # The reference displacement lies in the equality nullspace by
    # construction. Its sign also orients the active interval faces.
    d = rng.choice((-1.,1.),n)/16.
    cols = matrix(rng,n,m,width,ordered)
    v = rng.integers(1,5,(m,width))*rng.choice((-1.,1.),(m,width))/16.
    v[:,0] = 1.
    v[:ne,-1] = -np.sum(v[:ne,:-1]*d[cols[:ne,:-1]],axis=1)/d[cols[:ne,-1]]
    assert (v!=0).all()
    a = sp.csr_matrix((v.ravel(),cols.ravel(),width*np.arange(m+1)),shape=(m,n))
    if kind=="boxmix":
        a = sp.vstack((a,eye))
    p,a = p.tocsr(),a.tocsr()
    for mat in (p,a):
        mat.sum_duplicates()
        mat.eliminate_zeros()
        mat.sort_indices()
    m = a.shape[0]
    eq = np.arange(m)<ne
    ad = a@d
    assert np.all(ad[eq]==0.) and np.max(abs(ad))<.5
    x0 = rng.integers(-32,33,n)/32.
    y0 = rng.integers(1,16,m)/32.
    y0[eq] *= rng.choice((-1.,1.),ne)
    signs = np.where(ad>0,-1.,1.)
    choices = rng.integers(0,10,m)
    samples = []
    for k in range(steps):
        x = x0 + (k%4)*rng.integers(-2,3,n)/32.
        active = (choices+k)%10 < (2 if kind in ("linear","boxmix") else 3)
        y = np.where(eq,y0,np.where(active,signs*y0,0.))
        z = a@x
        lo,hi = z-(~eq & (y>=0)),z+(~eq & (y<=0))
        q = -(p@x + a.T@y)
        trial = x+d
        ax = a@trial
        assert np.all(lo<=ax) and np.all(ax<=hi) and not np.array_equal(x,trial)
        assert trial@(.5*(p@trial)+q) > x@(.5*(p@x)+q)
        sample = q,lo,hi,x,y
        assert max(check(p,a,sample,x,y)) == 0.
        samples.append(sample)
    return p,a,samples,d


def fixture(kind,n,seed,steps):
    return generate(kind,n,seed,steps)[:3]


if __name__ == "__main__":
    main(PRESETS,fixture)
