"""Strictly feasible QPs without planted minimizers. Bound objective by duality."""
import functools
import numpy as np
from scipy import sparse as sp
from compare import run_piqp,run_proxqp,norm
from general import matrix
from structure import main,differences

PRESETS = {
    "smoothing": (64,512,2048),
    "ties": (64,256,1024),
    "random": (64,256,1024),
    "network": (64,256,1024),
    "allocation": (64,192,512),
    "isotropic": (48,96,192),
}


def bounds(p,a,sample,x,y):
    q,l,u,center,mu = sample
    if not np.isfinite(x).all() or not np.isfinite(y).all():
        return [float("inf")]*4
    px,ax,aty = p@x,a@x,a.T@y
    residual = px+q+aty
    violation = ax-np.clip(ax,l,u)
    primal = norm(violation)/(1+norm(ax))
    dual = norm(residual)/(1+max(norm(px),norm(q),norm(aty)))
    edge = np.where(y>=0,u,l)
    # A multiplier pointing to an absent endpoint cannot provide a
    # finite dual bound. Keep its original residual and charge its
    # magnitude as in compare.py; set that component to zero ONLY for
    # constructing a lower bound with finite support.
    finite = np.isfinite(edge)
    comp = norm(y*np.where(finite,ax-edge,1.))/(1+norm(y)*max(1,norm(ax)))
    if not finite.all():
        y=np.where(finite,y,0.)
        edge=np.where(finite,edge,ax)
        residual=px+q+a.T@y
    # P >= mu I. Minimize the strong convexity minorant of the
    # Lagrangian, and move x toward an independently known interior
    # point just far enough for all intervals to admit it.
    lower = x @ (.5*px+q) + y @ (ax-edge) - residual@residual/(2*mu)
    z = a@center
    margin = np.where(violation>=0,u-z,z-l)
    assert np.all(margin>0)
    alpha = np.max(abs(violation)/(margin+abs(violation)),initial=0.)
    trial = x + alpha*(center-x)
    upper = trial @ (.5*(p@trial)+q)
    scale = 1+max(abs(lower),abs(upper))
    gap = abs(upper-lower)/scale
    return primal,dual,comp,gap


def generate(kind,n,seed,steps):
    rng = np.random.default_rng(seed)
    eye = sp.eye(n,format="csr")
    def sparse(m,w):
        cols = matrix(rng,n,m,w)
        values = rng.integers(1,9,(m,w))*rng.choice((-1.,1.),(m,w))/16.
        values[:,0] = 1.
        return sp.csr_matrix((values.ravel(),cols.ravel(),w*np.arange(m+1)),shape=(m,n))
    def dense(m,den):
        return sp.csr_matrix(rng.integers(-16,17,(m,n))/den)
    if kind=="smoothing":
        first = eye[1:]-eye[:-1]
        second = first[1:]-first[:-1]
        mu = .125
        gram = sp.vstack((second,first/2.))
        a = sp.vstack((eye,first,second))
    elif kind=="ties":
        links = np.arange(n)
        pair = differences(n,links,(links+1)%n)
        mu = .5
        gram = pair
        a = sp.vstack((eye,eye+pair/256.))
    elif kind=="random":
        gram = sparse(n,3)
        mu = .125
        a = sp.vstack((eye,sparse(n,5)))
    elif kind=="network":
        links = np.arange(n)
        incid = differences(n,links,(links+rng.integers(1,n,n))%n)
        ring = differences(n,links,(links+1)%n)
        mu = .25
        gram = sp.vstack((incid,ring))
        a = sp.vstack((incid,ring,eye))
    elif kind=="allocation":
        mu = .25
        factors = dense(8,128.)
        groups = sp.csr_matrix((np.ones(n),(np.arange(n)//16,np.arange(n))))
        gram = factors
        a = sp.vstack((eye,groups,factors))
    elif kind=="isotropic":
        mu = .125
        gram = dense(n,128.)
        a = dense(n+n//2,128.)
    else:
        raise ValueError(kind)
    p,a = (mu*eye+gram.T@gram).tocsr(),a.tocsr()
    for mat in (p,a):
        mat.sum_duplicates()
        mat.eliminate_zeros()
        mat.sort_indices()
    m = a.shape[0]
    # The objective does not use any primal point or multipliers.
    q0 = rng.integers(-64,65,n)/32.
    base = rng.integers(-16,17,n)/64.
    lo,hi = rng.integers(3,33,(2,m))/64.
    if kind=="ties":
        lo[n:],hi[n:] = lo[:n],hi[:n]
    if kind=="allocation":
        lo[:n],hi[:n] = 1/8,1/8
    data=[]
    for i in range(steps):
        q = q0 + (i%4)*rng.integers(-8,9,n)/64.
        center = base + (i%4)*rng.integers(-2,3,n)/128.
        z = a@center
        data.append((q,z-lo,z+hi,center,mu))
    return p,a,data,gram.tocsr()


def fixture(kind,n,seed,steps):
    return generate(kind,n,seed,steps)[:3]


if __name__=="__main__":
    main(PRESETS,fixture,{
        "piqp_dense":functools.partial(run_piqp,dense=True),
        "proxqp_dense":functools.partial(run_proxqp,dense=True)},
        verify=bounds,objective="relative_gap")
