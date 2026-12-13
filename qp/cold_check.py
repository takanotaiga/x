"""Exact curvature and objective interval replay, including singular dense P."""
import argparse
import csv
from fractions import Fraction as F
import sys
import numpy as np
from cold import PRESETS,generate
from compare import bridge,run_xqp
from structural_check import rows,vec,product
from gap_check import gap,check_curvature


def check_singular(p,g):
    assert g.shape[0]<g.shape[1]

    def lattice(a,scale):
        shifted=a*scale
        assert abs(shifted.data).max()<2**52
        assert np.array_equal(shifted.data,np.rint(shifted.data))
        return shifted.astype(np.int64)
    gi=lattice(g,256)
    pi=lattice(p,256**2)
    assert int(max(abs(gi.data)))**2*g.shape[0]<2**61
    assert not (gi.T@gi!=pi).nnz


def singular_gap(p,a,sample,x,y):
    q,l,u,c,mu=sample
    assert not mu
    q,l,u,c,x,y=map(vec,(q,l,u,c,x,y))
    n=len(q)
    d=min(sum(abs(v) if i==j else -abs(v) for j,v in row)
          for i,row in enumerate(a[:n]))
    assert d>0
    radius=max(max(map(abs,l[:n])),max(map(abs,u[:n])))/d
    px,ax,ac=product(p,x),product(a,x),product(a,c)
    residual=[z+v for z,v in zip(px,q,strict=True)]
    normal=alpha=slack=F(0)
    for i,row in enumerate(a):
        assert l[i]<ac[i]<u[i]
        if ax[i]>u[i]:
            alpha=max(alpha,(ax[i]-u[i])/(ax[i]-ac[i]))
        elif ax[i]<l[i]:
            alpha=max(alpha,(l[i]-ax[i])/(ac[i]-ax[i]))
        normal=max(normal,abs(ax[i]-min(u[i],max(l[i],ax[i]+y[i]))))
        slack+=y[i]*(ax[i]-(u[i] if y[i]>=0 else l[i]))
        for j,v in row:
            residual[j]+=v*y[i]

    def value(x,hx):
        return sum(t*(v+z/2) for t,v,z in zip(x,q,hx,strict=True))
    lo=value(x,px)+slack-sum(v*t+radius*abs(v) for v,t in zip(residual,x,strict=True))
    point=[xi+alpha*(ci-xi) for xi,ci in zip(x,c,strict=True)]
    assert all(low<=v<=high for low,v,high in zip(l,product(a,point),u,strict=True))
    hi=value(point,product(p,point))
    assert hi>=lo
    return normal,max(map(abs,residual)),(hi-lo)/(1+max(abs(hi),abs(lo)))


def main():
    ap=argparse.ArgumentParser()
    ap.add_argument("--lib",required=True)
    ap.add_argument("--seed",type=int,required=True)
    args=ap.parse_args()
    lib=bridge(args.lib)
    out=csv.writer(sys.stdout,lineterminator="\n")
    out.writerow(("case n status verified normal_inf stationarity_inf relative_gap").split())
    failures=0
    for name,sizes in PRESETS.items():
        for n in sizes:
            p,a,sample,g=generate(name,n,args.seed)
            if sample[-1]:
                check_curvature(p,g,sample[-1])
                verify=gap
            else:
                check_singular(p,g)
                verify=singular_gap
            (status,x,y,*_),=list(run_xqp(p,a,[sample],1e-7,lib))
            errors=verify(rows(p),rows(a),sample,x,y) if status=="solved" else []
            ok=bool(errors) and max(errors)<=F(1,1000000)
            failures+=int(not ok)
            out.writerow([name,n,status,int(ok),*(f"{float(v):.9g}" for v in errors)])
            sys.stdout.flush()
    if failures:
        raise SystemExit(f"{failures} unverified cases")


if __name__=="__main__":
    main()
