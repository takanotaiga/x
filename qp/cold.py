"""Independent cold QPs. The data generator has no optimizer, dual or target face."""
import numpy as np
from scipy import sparse as sp
from compare import norm
from general import matrix
from gap import bounds as positive_bounds

PRESETS={kind:((64,128,224) if kind.startswith("dense") else (128,384,768))
         for kind in ("local","long","random","shuffled","dense_spd","dense_psd")}


def generate(kind,n,seed):
    domain=list(PRESETS).index(kind)
    stage=PRESETS[kind].index(n)
    rng=np.random.default_rng([seed,domain,n,661])
    mu=(1/4,1/32,1/256)[stage]
    m=3*n//2

    def sparse(count,width,step):
        if kind=="random":
            cols=matrix(rng,n,count,width)
        else:
            radius=(5 if kind=="local" else 11)
            offsets=np.argpartition(rng.random((count,radius)),width-2,axis=1)[:,:width-1]+1
            base=np.minimum(n-radius-1,(np.arange(count)*step)%n)
            cols=np.column_stack([base,base[:,None]+offsets])
            if kind=="long":
                index=np.arange(0,count,21)
                cols[index,1]=(base[index]+n//2)%n
        vals=rng.integers(1,10,(count,width))*rng.choice((-1.,1.),(count,width))/16.
        vals[:,0]=1.
        return sp.csr_matrix((vals.ravel(),cols.ravel(),width*np.arange(count+1)),shape=(count,n))

    if kind.startswith("dense"):
        rank=n
        if kind=="dense_psd":
            rank=(3*n//4,n//2,n//3)[stage]
            mu=0.
        g=sp.csr_matrix(rng.integers(-12,13,(rank,n))/128.)
        data=rng.integers(-12,13,(m,n))/128.
        if not mu:
            # Strongly row-dominant dense first block: a certificate of
            # boundedness, not an identity or a solution supplied to a solver.
            data[:n]=rng.integers(-2,3,(n,n))/1024.
            data[np.arange(n),np.arange(n)]=rng.choice([-1.,1.],n)
        a=sp.csr_matrix(data)
    else:
        g=sparse(n,3,5)
        a=sparse(m,5,7)
        if kind=="shuffled":
            perm=rng.permutation(n)
            g,a=g[:,perm].tocsr(),a[:,perm].tocsr()
    p=(mu*sp.eye(n)+g.T@g).tocsr()
    for mat in p,a,g:
        mat.sum_duplicates()
        mat.eliminate_zeros()
        mat.sort_indices()
    q=rng.integers(-32,33,n)/32.
    center=rng.integers(-24,25,n)/128.
    lo,hi=rng.integers(6,53,(2,m))/64.
    base=a@center
    return p,a,(q,base-lo,base+hi,center,mu),g


def bounds(p,a,sample,x,y):
    q,l,u,c,mu=sample
    if mu:
        return positive_bounds(p,a,sample,x,y)
    if not np.isfinite(x).all() or not np.isfinite(y).all():
        return [float("inf")]*4
    px,ax,aty=p@x,a@x,a.T@y
    residual=px+q+aty
    violation=ax-np.clip(ax,l,u)
    primal=norm(violation)/(1+norm(ax))
    dual=norm(residual)/(1+max(norm(px),norm(q),norm(aty)))
    edge=np.where(y>=0,u,l)
    comp=norm(y*(ax-edge))/(1+norm(y)*max(1,norm(ax)))
    n=len(q)
    d=np.min(2*abs(a.diagonal())-np.asarray(abs(a[:n]).sum(axis=1)).ravel())
    assert d>0
    radius=max(norm(l[:n]),norm(u[:n]))/d
    lower=x@(.5*px+q)+y@(ax-edge)-residual@x-radius*np.sum(abs(residual))
    z=a@c
    margin=np.where(violation>=0,u-z,z-l)
    assert np.all(margin>0)
    alpha=np.max(abs(violation)/(margin+abs(violation)),initial=0.)
    trial=x+alpha*(c-x)
    upper=trial@(.5*(p@trial)+q)
    gap=abs(upper-lower)/(1+max(abs(lower),abs(upper)))
    return primal,dual,comp,gap
