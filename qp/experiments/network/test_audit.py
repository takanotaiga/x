"""Cross-check scaled integers against direct rational arithmetic."""
from fractions import Fraction as F
import numpy as np
from audit import Audit
from cases import sequence


def direct(frame,xy):
    p,q,a,l,u,c=[np.vectorize(F,otypes=[object])(v) for v in frame]
    x,y=np.split(np.vectorize(F,otypes=[object])(xy),[len(q)])
    z=a@x
    at=a.T@y
    px=p@x
    r=px+q+at
    v=np.maximum(z-u,l-z)
    comp=y*(z-np.where(y>=0,u,l))
    normal=max(abs(z-np.clip(z+y,l,u)))
    dual=max(abs(r)/(1+np.maximum(np.maximum(abs(px),abs(q)),abs(at))))
    alpha=max([F(0)]+[b/abs(i-j) for b,i,j in zip(v,z,a@c) if b>0])
    h=x+alpha*(c-x)
    lo=x@(px/2+q)+sum(comp)-2*(r@r)
    hi=h@(p@h/2+q)
    vals=max(F(0),max(v)),normal,max(abs(comp)/(1+abs(y))),dual,(hi-lo)/(1+max(abs(lo),abs(hi)))
    return tuple(map(float,vals))


if __name__=='__main__':
    if not __debug__:
        raise RuntimeError('assertions required')
    rng=np.random.default_rng(499)
    for family in ('exchange','rolling','basket'):
        f=next(sequence(family,24,rng))
        audit=Audit(f)
        for x in (f[-1],rng.normal(size=24)):
            xy=np.r_[x,rng.normal(size=len(f[3]))]
            assert audit.check(xy)[1]==direct(f,xy)
        for k in (0,5):
            broken=list(f)
            broken[k]=np.zeros_like(broken[k])
            try:
                Audit(broken)
            except AssertionError:
                continue
            raise AssertionError('invalid domain accepted')
    print('six direct rational cross-checks and six domain rejections passed')
