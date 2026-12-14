"""Exact dyadic arithmetic on original P,q,A,l,u and candidate output."""
from fractions import Fraction as F
import numpy as np

METRICS=('primal','normal','complement','stationarity','width')
GATE=F(1,10**6)


def ratios(a):
    return [float(z).as_integer_ratio() for z in a.flat]


def scaled(values,d):
    return np.array([v*(d//w) for v,w in values],dtype=object)


class Audit:
    def __init__(self,frame):
        p,q,a,l,u,c=frame
        self.m,self.n=a.shape
        values=list(map(ratios,frame))
        d=self.d=max(4,max(w for row in values for _,w in row))
        pi,self.q,ai,self.l,self.u,self.c=[scaled(v,d) for v in values]
        self.p=pi.reshape(p.shape)
        self.a=ai.reshape(a.shape)
        assert np.array_equal(self.p,self.p.T)
        # Exact Gershgorin bound P >= I/4.
        assert min(2*np.diag(self.p)-np.sum(abs(self.p),axis=1))>=d//4
        self.ac=self.a@self.c
        assert (self.ac>self.l*d).all() and (self.ac<self.u*d).all()
        assert self.u[0]<self.l[1] and np.array_equal(a[:self.n],np.eye(self.n))
        self.cache={}

    def check(self,xy):
        if xy.shape!=(self.n+self.m,) or not np.isfinite(xy).all():
            return 'invalid',None
        key=xy.tobytes()
        if key not in self.cache:
            self.cache[key]=self._verify(xy)
        return self.cache[key]

    def _verify(self,xy):
        d=self.d
        a=ratios(xy)
        t=max(d,max(w for _,w in a))
        x,y=np.split(scaled(a,t),[self.n])
        z,at=self.a@x,self.a.T@y
        px,q=self.p@x,self.q*t
        r=px+q+at
        l,u=self.l*t,self.u*t
        violation=np.maximum(l-z,z-u)
        primal=F(max(0,max(violation)),d*t)
        normal=F(max(abs(z-np.clip(z+y*d,l,u))),d*t)
        comp=y*(z-np.where(y>=0,u,l))
        complement=max(F(abs(v),d*t*(t+abs(w))) for v,w in zip(comp,y))
        dual=max(F(abs(v),d*t+max(abs(a),abs(b),abs(c)))
                 for v,a,b,c in zip(r,px,q,at))
        # alpha is the smallest fraction of the line from x to the
        # interior witness that restores all constraints.
        alpha=F(0)
        if primal:
            ac=self.ac*(t//d)
            alpha=max(F(v,abs(a-b)) for v,a,b in zip(violation,z,ac) if v>0)
        n,m=alpha.numerator,alpha.denominator
        h=(m-n)*x+n*self.c*(t//d)
        ah=self.a@h
        assert (ah>=l*m).all() and (ah<=u*m).all()
        upper=F(h@(self.p@h+2*m*q),2*d*t*t*m*m)
        # min L >= L(x,y) - ||grad L||^2/(2 mu), mu=1/4.
        f=x@(px+2*q)
        lower=F(d*f+2*d*sum(comp)-4*(r@r),2*d*d*t*t)
        assert lower<=upper
        width=(upper-lower)/(1+max(abs(upper),abs(lower)))
        vals=primal,normal,complement,dual,width
        failures='+'.join(k for k,v in zip(METRICS,vals) if v>GATE)
        return failures or 'ok',tuple(map(float,vals))
