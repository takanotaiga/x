"""Exact a posteriori primal and dual bounds on unplanted synthetic QPs."""
import argparse
import csv
from fractions import Fraction as F
import sys
import numpy as np
from scipy import sparse as sp
from compare import bridge,run_xqp
from gap import PRESETS,generate
from structural_check import rows,vec,product


def check_curvature(p,g,mu):
    # All generated factors fit the 1/256 lattice. Check the represented
    # matrices exactly; guard the integer product and the diagonal shift.
    def lattice(a,k):
        b = a*k
        assert np.max(abs(b.data),initial=0)<2**52
        assert (np.round(b.data)==b.data).all()
        return b.astype(np.int64)
    pi = lattice(p,256**2)
    gi = lattice(g,256)
    shift = int(mu*256**2)
    assert 0<shift==mu*256**2
    bound = int(np.max(abs(gi.data),initial=0))**2*gi.shape[0]+shift
    assert bound<2**61
    expected = gi.T@gi+shift*sp.eye(p.shape[0],dtype=np.int64,format="csr")
    if (pi!=expected).nnz:
        raise ValueError("incorrect lower curvature bound")


def gap(p,a,sample,x,y):
    q,l,u,c,mu = sample
    mu = F(float(mu))
    q,c,x,y = map(vec,(q,c,x,y))
    l,u=([F(float(v)) if np.isfinite(v) else float(v) for v in side] for side in (l,u))
    px,ax = product(p,x),product(a,x)
    ac = product(a,c)
    dx = [xi+qi for xi,qi in zip(px,q,strict=True)]
    alpha = normal = slack = F(0)
    for i,row in enumerate(a):
        if not l[i]<ac[i]<u[i]:
            raise ValueError("center not strictly interior")
        if ax[i]>u[i]:
            alpha=max(alpha,(ax[i]-u[i])/(ax[i]-ac[i]))
        if ax[i]<l[i]:
            alpha=max(alpha,(l[i]-ax[i])/(ac[i]-ax[i]))
        normal=max(normal,abs(ax[i]-min(u[i],max(l[i],ax[i]+y[i]))))
        edge=u[i] if y[i]>=0 else l[i]
        if not isinstance(edge,F):
            continue
        slack+=y[i]*(ax[i]-edge)
        for j,v in row:
            dx[j]+=v*y[i]
    def value(x,hx):
        return sum(t*(c+h/2) for t,c,h in zip(x,q,hx,strict=True))
    lo = value(x,px)+slack-sum(t*t for t in dx)/(2*mu)
    point = [xi+alpha*(ci-xi) for xi,ci in zip(x,c,strict=True)]
    for z,lower,upper in zip(product(a,point),l,u,strict=True):
        if not lower<=z<=upper:
            raise ValueError("primal bound witness not feasible")
    hi = value(point,product(p,point))
    if hi<lo:
        raise ValueError("upper bound below lower bound")
    return normal,max(map(abs,dx)),(hi-lo)/(1+max(abs(hi),abs(lo)))


def main():
    ap=argparse.ArgumentParser()
    ap.add_argument("--lib",required=True)
    ap.add_argument("--pins",action="store_true")
    ap.add_argument("--routes",action="store_true")
    ap.add_argument("--seed",type=int,default=9824)
    ap.add_argument("--limit",type=int,default=2048)
    ap.add_argument("--steps",type=int,default=2)
    args=ap.parse_args()
    lib=bridge(args.lib)
    out=csv.writer(sys.stdout,lineterminator="\n")
    fields = ["case","n","calls","passed","status","normal_inf","stationarity_inf","relative_gap"]
    out.writerow(fields + (["bypass","fallback","pin_solved"] if args.routes else []))
    failures=0
    presets,make=PRESETS,generate
    if args.pins:
        from pins import PRESETS as presets, generate as make
    for name,sizes in presets.items():
        for n in sizes:
            if n>args.limit:
                continue
            p,a,data,g=make(name,n,args.seed,args.steps)
            check_curvature(p,g,data[0][-1])
            pe,ae=rows(p),rows(a)
            worst=[F(0)]*3
            passed=0
            statuses=set()
            counts=[0,0,0]
            for sample,r in zip(data,run_xqp(p,a,data,1e-7,lib),strict=True):
                status,x,y,*_=r
                statuses.add(status)
                if args.routes:
                    route=lib.xqp_pin_route()
                    if not 0<=route<=2:
                        raise ValueError("adapter does not expose pin diagnostics")
                    counts[route]+=1
                if status!="solved":
                    continue
                errors=gap(pe,ae,sample,x,y)
                worst=list(map(max,zip(worst,errors,strict=True)))
                passed+=int(max(errors)<=F(1,1000000))
            out.writerow([name,n,len(data),passed,"|".join(sorted(statuses)),
                          *(format(float(v),".8g") for v in worst)] + (counts if args.routes else []))
            sys.stdout.flush()
            failures+=len(data)-passed
    if failures:
        raise SystemExit(f"{failures} unverified calls")


if __name__=="__main__":
    main()
