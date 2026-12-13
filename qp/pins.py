"""Strictly feasible signed-box QPs; no planted solution or active set."""
import functools
import numpy as np
from scipy import sparse as sp
from compare import run_piqp,run_proxqp
from gap import bounds
from general import matrix
from structure import main

PRESETS = {name:(64,192,512) for name in ("sectors","gram_box","signed","loose")}


def generate(kind,n,seed,steps):
    rng=np.random.default_rng(seed)
    mu=.25
    eye=sp.eye(n,format="csr")
    rank=12 if kind in ("sectors","signed") else n
    gram=sp.csr_matrix(rng.integers(-8,9,(rank,n))/(64. if rank==12 else 128.))
    p=(mu*eye+gram.T@gram).tocsr()
    signed=rng.choice((-2.,-.5,.25,1.,4.),n)
    box=sp.diags(signed)
    if kind=="sectors":
        block=sp.csr_matrix((np.ones(n),(np.arange(n)//16,rng.permutation(n))))
        extra=sp.vstack((block,gram[:4]))
    elif kind in ("gram_box","signed"):
        count=n//8
        cols=matrix(rng,n,count,4)
        values=rng.choice((-1.,-.75,.5,1.),(count,4))
        extra=sp.csr_matrix((values.ravel(),cols.ravel(),4*np.arange(count+1)),shape=(count,n))
    elif kind=="loose":
        extra=sp.csr_matrix(rng.integers(-8,9,(n//8,n))/128.)
    else:
        raise ValueError(kind)
    a=sp.vstack((box,extra)).tocsr()
    m=a.shape[0]
    order=rng.permutation(m)
    a=a[order].tocsr()
    for mat in (p,a):
        mat.sum_duplicates()
        mat.eliminate_zeros()
        mat.sort_indices()
    q0=rng.integers(-96,97,n)/32.
    center=rng.integers(-16,17,n)/64.
    margin=rng.integers(2,32,(2,m))/64.
    margin[:,:n]*=np.abs(signed)
    if kind=="sectors":
        margin[:,:n]*=.5
    if kind=="signed":
        margin[0,::9]=np.inf
        margin[1,4::9]=np.inf
    if kind=="loose":
        margin[:,:n]*=128.
    lo,hi=margin[:,order]
    samples=[]
    for i in range(steps):
        q=q0+(i%4)*rng.integers(-16,17,n)/64.
        c=center+(i%4)*rng.integers(-2,3,n)/128.
        z=a@c
        samples.append((q,z-lo,z+hi,c,mu))
    return p,a,samples,gram


def fixture(kind,n,seed,steps):
    return generate(kind,n,seed,steps)[:3]


if __name__=="__main__":
    main(PRESETS,fixture,{
        "piqp_dense":functools.partial(run_piqp,dense=True),
        "proxqp_dense":functools.partial(run_proxqp,dense=True)},
        verify=bounds,objective="relative_gap")
