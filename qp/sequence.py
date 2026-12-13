"""Correlated and jumping vector sequences; no planted minimizers."""
import functools
import numpy as np
from scipy import sparse as sp
from compare import run_piqp,run_proxqp
from gap import generate as base_problem,bounds
from general import matrix
from structure import main

PRESETS={
    "nonlocal":(192,384),
    "mixed":(192,384),
    "graph":(192,384),
    "dense":(64,128),
    "band":(256,768),
    "jump":(192,384),
}


def generate(kind,n,seed,steps):
    base={"nonlocal":"random","mixed":"random","graph":"network",
          "dense":"isotropic","band":"smoothing","jump":"random"}[kind]
    p,a,_,g=base_problem(base,n,seed,1)
    rng=np.random.default_rng([seed,n,907])
    mu={"random":.125,"network":.25,"isotropic":.125,"smoothing":.125}[base]
    if kind in ("nonlocal","jump"):
        # Remove all singleton rows and give the two families the same
        # first problem. They subsequently diverge in q and all bounds.
        mu=.0625
        p=(g.T@g+mu*sp.eye(n)).tocsr()
        cols=matrix(rng,n,n,5)
        values=rng.integers(1,9,(n,5))*rng.choice((-1.,1.),(n,5))/16.
        values[:,0]=1.
        a=sp.csr_matrix((values.ravel(),cols.ravel(),5*np.arange(n+1)),shape=(n,n))
    for mat in (p,a):
        mat.sum_duplicates()
        mat.eliminate_zeros()
        mat.sort_indices()
    samples=[]
    for j in range(steps):
        if j==0 or kind=="jump":
            q=rng.integers(-64,65,n)/32.
            center=rng.integers(-16,17,n)/64.
            margins=rng.integers(4,33,(2,a.shape[0]))/64.
        else:
            q=q+rng.integers(-4,5,n)/64.
            center=center+rng.integers(-2,3,n)/128.
            margins=np.maximum(1/32,margins+rng.integers(-2,3,margins.shape)/256.)
        z=a@center
        samples.append((q,z-margins[0],z+margins[1],center,mu))
    return p,a,samples,g


def fixture(kind,n,seed,steps):
    return generate(kind,n,seed,steps)[:3]


if __name__=="__main__":
    main(PRESETS,fixture,{
         "piqp_dense":functools.partial(run_piqp,dense=True),
         "proxqp_dense":functools.partial(run_proxqp,dense=True)},
         verify=bounds,objective="relative_gap")
