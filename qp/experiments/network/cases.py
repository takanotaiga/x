"""Unplanted synthetic forecasts and capacities, not optimality constructions."""
from hashlib import sha256
import numpy as np

CASES=tuple(f'{family}{n}' for family in ('exchange','rolling','basket') for n in (24,80))
FRAMES=24


def topology(family,n,rng):
    if family=='exchange':
        width={24:6,80:10}[n]
        for i in range(n):
            if i%width:
                yield [i-1,i], [1.,-1.]
            if i>=width:
                yield [i-width,i], [1.,-1.]
    elif family=='rolling':
        for i in range(1,n):
            yield [i-1,i], [-1.,1.]
        for i in range(0,n-6,2):
            width=3+2*((i//2)%3)
            yield np.arange(i,i+width), np.linspace(.5,1.,width)
    elif family=='basket':
        for i in range(n):
            size=2+i%7
            yield np.sort(rng.choice(n,size,replace=False)), rng.choice([-1.,1.],size)
    else:
        raise ValueError(family)


def sequence(family,n,rng):
    rows=list(topology(family,n,rng))
    # Committed operating profile, disjoint first two operating bands.
    center=rng.uniform(.8,1.2,n)
    center[:2]=.4,1.7
    box=rng.uniform(.25,.38,n)
    cost=rng.uniform(1.6,3.,n)
    factors=rng.uniform(-1.,1.,(n,4))
    phase=rng.uniform(0.,2*np.pi,n)
    amp=rng.uniform(.24,.43,n)
    rate=rng.uniform(.35,1.25,n)
    pattern=np.zeros((len(rows),n))
    for i,(columns,weights) in enumerate(rows):
        pattern[i,columns]=weights*rng.uniform(.8,1.2,len(columns))
    coeff_phase=rng.uniform(0.,2*np.pi,pattern.shape)
    limits=rng.uniform(.17,.28,len(rows))
    for j in range(FRAMES):
        t=j*.095
        w=cost*(1.+.05*np.sin(phase+t))
        f=factors+.08*np.sin(t+phase[:,None]+np.arange(4))
        p=np.diag(w)+(.18/n)*(f@f.T)
        p=np.triu(p)+np.triu(p,1).T
        forecast=center+amp*np.sin(phase+rate*t)+.04*np.cos(3*t-phase)
        q=-w*forecast
        a=pattern*(1.+.09*np.sin(coeff_phase+t))
        cap=limits*np.linalg.norm(a,axis=1)
        mat=np.vstack([np.eye(n),a])
        radius=np.r_[box,cap]
        base=mat@center
        yield p,q,mat,base-radius,base+radius,center


def groups(seed):
    rng=np.random.default_rng(seed)
    data={}
    for family in ('exchange','rolling','basket'):
        for n in (24,80):
            seq=list(sequence(family,n,rng))
            for a,b in zip(seq,seq[1:]):
                assert not np.array_equal(a[0],b[0])
                assert np.array_equal(a[2]!=0,b[2]!=0)
                mask=a[2][n:]!=0
                assert (a[2][n:][mask]!=b[2][n:][mask]).all()
            data[f'{family}{n}']=seq
    assert tuple(data)==CASES
    return data


def digest(seq):
    h=sha256()
    for row in seq:
        for a in row:
            h.update(a.astype('<f8',copy=False).tobytes())
    return h.hexdigest()


def inputs(seq):
    m,n=seq[0][2].shape
    packet=[]
    for p,q,a,l,u,c in seq:
        assert p.shape==(n,n) and a.shape==(m,n)
        assert q.shape==c.shape==(n,) and l.shape==u.shape==(m,)
        assert np.array_equal(a[:n],np.eye(n))
        packed=np.zeros((m,17))
        for i,row in enumerate(a):
            cols=np.flatnonzero(row)
            k=len(cols)
            assert 1<=k<=8
            packed[i,0]=k
            packed[i,1:2*k+1:2]=cols
            packed[i,2:2*k+1:2]=row[cols]
        packet.append(np.concatenate([p.ravel(order='F'),q,l,u,c,packed.ravel()]))
    arr=np.array(packet)
    assert arr.shape==(len(seq),n*n+2*n+19*m) and np.isfinite(arr).all()
    return arr,n,m
