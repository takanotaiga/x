"""Structured multi-term local rows; independently drawn time-varying QPs."""
import numpy as np
from scipy import sparse as sp
from gap import bounds
from structure import main

# (seed domain, maximum span, rows per four variables, diagonal shift)
CASES={
    "channel":(1,5,6,1/4),
    "process":(2,11,7,1/8),
    "multiscale":(3,16,5,1/16),
    "shuffle":(4,7,6,1/4),
    "longlink":(5,8,5,1/8),
    "loose":(6,9,6,1/4),
}
PRESETS={k:(192,576) for k in CASES}


def generate(kind,n,seed,steps):
    domain,radius,density,mu=CASES[kind]
    rng=np.random.default_rng([seed,domain,n,517])
    m=n*density//4

    def stencil(count,salt):
        # Moving stencils, varying widths, signs, position and magnitudes.
        values,cols,starts=[],[],[0]
        for i in range(count):
            anchor=(i*salt)%n
            span=int(rng.integers(2,radius+1))
            left=min(max(anchor-span//2,0),n-1-span)
            choices=[j for j in range(left,left+span+1) if j!=anchor]
            width=int(rng.integers(1,min(span,5)+1))
            subset=rng.choice(choices,width,replace=False).tolist()
            if kind=="longlink" and i%24==0:
                subset[0]=(anchor+n//2)%n
            for j in sorted(subset+[anchor]):
                cols.append(j)
                if j==anchor:
                    values.append((6+int(rng.integers(5)))/8.)
                else:
                    values.append(int(rng.integers(1,9))*(1 if rng.integers(2) else -1)/16.)
            starts.append(len(cols))
        return sp.csr_matrix((values,cols,starts),shape=(count,n))

    g=stencil(5*n//4,5)
    a=stencil(m,7)
    if kind=="shuffle":
        order=rng.permutation(n)
        g,a=g[:,order].tocsr(),a[:,order].tocsr()
    p=(g.T@g+mu*sp.eye(n)).tocsr()
    for mat in p,a,g:
        mat.sum_duplicates()
        mat.eliminate_zeros()
        mat.sort_indices()
    q0=rng.integers(-48,49,n)/32.
    c0=rng.integers(-12,13,n)/64.
    b0=rng.integers(4,31,(2,m))/64.
    if kind=="loose":
        b0*=6
    else:
        b0[:,::7]*=2
    # Independent slopes and jitter; no chosen active set, x* or y*.
    dq=rng.integers(-4,5,n)/128.
    dc=rng.integers(-2,3,n)/256.
    db=rng.integers(-2,3,(2,m))/512.
    samples=[]
    for t in range(steps):
        q=q0+t*dq+rng.integers(-5,6,n)/128.
        c=c0+t*dc+rng.integers(-3,4,n)/256.
        d=np.maximum(1/32,b0+t*db+rng.integers(-2,3,(2,m))/256.)
        z=a@c
        samples.append((q,z-d[0],z+d[1],c,mu))
    return p,a,samples,g


def fixture(kind,n,seed,steps):
    return generate(kind,n,seed,steps)[:3]


if __name__=="__main__":
    main(PRESETS,fixture,verify=bounds,objective="relative_gap")
