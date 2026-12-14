"""Independent cold samples. Only the original P,q,A,l,u leave this file."""
from fractions import Fraction as F
import numpy as np

FAMILIES=('ordinary','scaled','linked','stiff','extreme','hidden')
SIZES=(12,24)
COUNT=8


def sample(rng,family,n):
    linked=family in ('linked','stiff','extreme')
    col,row={'ordinary':(0,2),'scaled':(14,14),'linked':(12,12),
             'stiff':(10,14),'extreme':(24,30),'hidden':(0,2)}[family]
    lo=0 if family=='scaled' else -col
    power=rng.integers(lo,col+1,n)
    power[:2]=lo,col
    scales=2.**rng.permutation(power)
    profile=rng.integers(-8,13,n)/8.
    width=rng.uniform(.24,.55,n)
    perm=rng.permutation(n)
    if family=='stiff':
        g=np.diff(np.eye(n),axis=0)
        k=g.T@g+2.**-20*np.eye(n)
    else:
        r=rng.uniform(-1.,1.,(n,3))
        k=np.diag(rng.uniform(1.4,2.4,n))+(.15/n)*(r@r.T)
        k=np.triu(k)+np.triu(k,1).T
    p=k*scales[:,None]*scales[None,:]
    forecast=profile+rng.normal(0.,.45,n)
    q=-scales*(k@forecast)
    a=list(np.eye(n))
    l=list((profile-width)/scales)
    u=list((profile+width)/scales)
    components=[]
    if linked:
        for i,j,h,f in perm.reshape(-1,4):
            components.extend([[i,j,h],[f]])
            # Three linked coordinates, a cycle, and an opposite duplicate.
            for left,right in [(i,j),(j,h),(h,i),(j,i)]:
                gain=2.**int(rng.integers(-row,row+1))
                v=np.zeros(n)
                v[left],v[right]=gain*scales[left],-gain*scales[right]
                a.append(v)
                l.append(gain*(profile[left]-profile[right]))
                u.append(l[-1])
    else:
        components=[[i] for i in perm]
    for j in range(n):
        size=int(rng.integers(2,5))
        ids=rng.choice(len(components),size,replace=False)
        cols=[rng.choice(components[k]) for k in ids]
        v=np.zeros(n)
        v[cols]=rng.choice([-1.,-.5,.5,1.],size)
        gain=2.**int(rng.integers(-row,row+1))
        if j==0:
            gain=2.**row
        center=gain*(v@profile)
        cap=gain*rng.uniform(.15,.48)
        a.append(gain*v*scales)
        l.append(center-cap)
        u.append(center+cap)
        if j==0 and family=='hidden':
            # A valid feasible point exists but two ordinary inequalities
            # force an equality not declared in the input.
            u[-1]=center
            a.append(a[-1].copy())
            l.append(center)
            u.append(center+cap)
        elif j==0:
            a.append(-2.*a[-1])
            l.append(-2.*u[-1])
            u.append(-2.*l[-2])
    # Check generation in exact arithmetic, even where no strict point
    # exists. This feasible profile never enters the driver or auditor.
    w=[F(float(v))/F(float(s)) for v,s in zip(profile,scales)]
    for r,lower,upper in zip(a,l,u):
        value=sum(F(float(r[k]))*w[k] for k in np.flatnonzero(r))
        assert F(float(lower))<=value<=F(float(upper))
    return p,q,np.array(a),np.array(l),np.array(u)


def samples(seed):
    rng=np.random.default_rng(seed)
    for family in FAMILIES:
        for n in SIZES:
            previous=None
            for _ in range(COUNT):
                case=sample(rng,family,n)
                support=case[2]!=0
                assert previous is None or not np.array_equal(support,previous)
                previous=support
                yield family,n,case
