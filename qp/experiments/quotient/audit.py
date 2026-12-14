"""Exact original-unit gate; no Newton system or floating-point reductions."""
from fractions import Fraction as F
import numpy as np

TOL=F(1,10**6)
METRICS=('primal','normal','complement','stationarity','width')


def vec(x):
    return [F(float(v)) for v in x]


def rows(a):
    return [[(j,F(float(v))) for j,v in enumerate(row) if v] for row in a]


def mv(a,x):
    return [sum((x[j]*v for j,v in row),F(0)) for row in a]


class Audit:
    def __init__(self,case,proof,ready):
        p,q,a,l,u=case
        n=self.n=len(q)
        assert np.array_equal(p,p.T) and np.array_equal(a[:n],np.eye(n))
        self.p,self.q,self.a,self.l,self.u=rows(p),vec(q),rows(a),vec(l),vec(u)
        self.mu=F(float(proof[0]))
        self.scale=vec(proof[1:n+1])
        assert self.mu>0 and min(self.scale)>0
        for i,row in enumerate(self.p):
            margin=sum((w if i==j else -abs(w))*self.scale[i]*self.scale[j]
                       for j,w in row)
            assert margin>=self.mu
        self.edges=[[] for _ in range(n)]
        for r,lo,hi in zip(self.a,self.l,self.u):
            assert lo<=hi
            if lo!=hi:
                continue
            (j,v),(k,w)=r
            self.edges[j].append((k,-v/w,lo/w))
            self.edges[k].append((j,-w/v,lo/v))
        self.center=None
        if ready:
            self.center=vec(proof[n+1:])
            self.ac=mv(self.a,self.center)
            assert all((lo==z if lo==hi else lo<z<hi)
                       for z,lo,hi in zip(self.ac,self.l,self.u))

    def witness(self,x):
        # Independent affine graph traversal, not the solver's elimination.
        # Keep each root coordinate. This projection and any subsequent
        # retraction are used only in the objective upper bound.
        h=x.copy()
        seen=set()
        for j in range(self.n):
            if j in seen:
                continue
            seen.add(j)
            todo=[j]
            while todo:
                k=todo.pop()
                for i,coef,offset in self.edges[k]:
                    v=coef*h[k]+offset
                    if i in seen:
                        assert h[i]==v
                    else:
                        h[i]=v
                        todo.append(i)
                        seen.add(i)
        alpha=F(0)
        for i,(z,lo,hi) in enumerate(zip(mv(self.a,h),self.l,self.u)):
            v=max(z-hi,lo-z)
            if v>0:
                if self.center is None:
                    return None
                alpha=max(alpha,v/abs(z-self.ac[i]))
        if alpha:
            h=[(1-alpha)*a+alpha*b for a,b in zip(h,self.center)]
        assert all(lo<=v<=hi for v,lo,hi in zip(mv(self.a,h),self.l,self.u))
        return h

    def objective(self,x):
        return sum(v*(a/2+q) for v,a,q in zip(x,mv(self.p,x),self.q))

    def check(self,xy):
        if not np.isfinite(xy).all():
            return 'invalid',{}
        x,y=vec(xy[:self.n]),vec(xy[self.n:])
        z=mv(self.a,x)
        at=[F(0)]*self.n
        comp=[]
        primal=normal=F(0)
        for row,v,q,lo,hi in zip(self.a,z,y,self.l,self.u):
            primal=max(primal,v-hi,lo-v)
            normal=max(normal,abs(v-min(hi,max(lo,v+q))))
            comp.append(q*(v-(hi if q>=0 else lo)))
            for j,w in row:
                at[j]+=w*q
        complement=max(abs(a)/(1+abs(b)) for a,b in zip(comp,y))
        r2=dual=F(0)
        for p,q,a,t in zip(mv(self.p,x),self.q,at,self.scale):
            g=p+q+a
            dual=max(dual,abs(g)/(1+max(abs(p),abs(q),abs(a))))
            r2+=(g*t)**2
        vals=dict(primal=primal,normal=normal,complement=complement,stationarity=dual)
        h=self.witness(x)
        if h is not None:
            lower=self.objective(x)+sum(comp)-r2/(2*self.mu)
            upper=self.objective(h)
            assert upper>=lower
            vals['width']=(upper-lower)/(1+max(abs(upper),abs(lower)))
        fail=[k for k,v in vals.items() if v>TOL]
        if h is None:
            fail.append('no_upper')
        return '+'.join(fail) or 'ok',{k:float(v) for k,v in vals.items()}
