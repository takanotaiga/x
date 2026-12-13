"""Larger planted sparse stress cases; no dependence on held-out instances."""
import numpy as np
from scipy import sparse as sp
import structure as harness
from compare import check

PRESETS = {
    "scaled_mpc": (256,1024,4096),
    "flow": (256,1024,4096),
    "stiff": (256,1024,4096),
    "contact": (256,1024,4096),
    "tall": (256,1024,4096),
    "rankdef": (256,1024,4096),
}


def fixture(kind,n,seed,steps):
    rng = np.random.default_rng(seed)
    eye = sp.eye(n,format="csr")
    ratio = np.ones(n)
    ne = 0
    if kind=="scaled_mpc":
        # Interleaved three-term linear dynamics, scaled rows and variables.
        ne = n//2-1
        j = np.arange(ne)
        dynamics = sp.csr_matrix((np.tile([-.97,-.5,1.],ne),
            2*np.repeat(j,3)+np.tile([0,1,2],ne),3*np.arange(ne+1)),
            shape=(ne,n))
        a = sp.vstack((dynamics,eye[1::2],eye[::2]),format="csr")
        p = sp.diags(rng.uniform(.5,2,n))
        ratio = np.exp2(rng.integers(-7,8,n))
    elif kind=="flow":
        # Variables are directed edge flows. Parallel arcs are allowed.
        ne = n//4
        src = np.arange(n)%ne
        dest = (src+rng.integers(1,ne,n))%ne
        dest[:ne] = (src[:ne]+1)%ne
        p = sp.diags(rng.uniform(.5,2,n))
        inc = sp.csr_matrix((np.tile([1.,-1.],n),
            np.stack([src,dest],axis=1).ravel(), 2*np.arange(n+1)),shape=(n,ne))
        a = sp.vstack((inc.T,eye),format="csr")
    elif kind=="stiff":
        k = int(np.sqrt(n))
        assert k*k==n
        points = np.arange(n).reshape(k,k)
        edge = harness.differences(n,np.r_[points[1:].ravel(),points[:,1:].ravel()],
                            np.r_[points[:-1].ravel(),points[:,:-1].ravel()])
        p = .002*eye + edge.T@edge
        a = eye
    elif kind in ("contact","rankdef"):
        # Weighted network energy with local and non-local interactions.
        links = np.arange(n)
        e = harness.differences(n,links,(links+rng.integers(1,n,n))%n)
        chain = harness.differences(n,links,(links+1)%n)
        p = chain.T@chain + .5*e.T@e
        if kind=="contact":
            p += .15*eye
            a = sp.vstack((e[::2],eye),format="csr")
        else:
            a = sp.vstack((eye[::8],chain),format="csr")
            ne = n//8
    elif kind=="tall":
        # Many narrow inequalities per variable.
        p = sp.diags(rng.uniform(.5,2,n))
        src = np.arange(6*n)%n
        dest = (src+rng.integers(1,n,6*n))%n
        a = harness.differences(n,src,dest)
    else:
        raise ValueError(kind)
    nrow = a.shape[0]
    row_ratio = np.exp2(rng.integers(-6,7,nrow)) if kind=="scaled_mpc" else np.ones(nrow)
    a = (sp.diags(row_ratio)@a@sp.diags(ratio)).tocsr()
    p = (sp.diags(ratio)@p@sp.diags(ratio)).tocsr()
    order = rng.permutation(n)
    p = p[order][:,order].tocsr()
    a = a[:,order].tocsr()
    ratio = ratio[order]
    for mat in (p,a):
        mat.sum_duplicates()
        mat.eliminate_zeros()
        mat.sort_indices()
    eq = np.arange(nrow)<ne
    x0 = rng.uniform(-1.,1.,n)
    dx = rng.uniform(-.2,.2,n)
    y0 = rng.uniform(-.5,.5,nrow)
    c = rng.uniform(0.,1.,nrow)
    tau = .06 if kind=="tall" else .25
    samples = []
    for k in range(steps):
        x = (x0+np.sin(k*1.2)*dx)/ratio
        y = y0*(1+.1*np.sin(.7*k))/row_ratio
        y[(~eq)&(((c+.1*k)%1.)>=tau)] = 0.
        b = a@x
        lo,hi = b-row_ratio*(~eq & (y>=0)), b+row_ratio*(~eq & (y<=0))
        q = -(p@x+a.T@y)
        sample = q,lo,hi,x,y
        assert max(check(p,a,sample,x,y)) < 1e-11
        samples.append(sample)
    return p,a,samples


if __name__ == "__main__":
    harness.main(PRESETS,fixture)
