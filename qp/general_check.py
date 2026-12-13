"""Rational check of planted KKT, a separate feasible point and solver outputs."""
import argparse
import csv
from fractions import Fraction as F
import sys
from compare import bridge, run_xqp
from general import PRESETS, generate
from structural_check import rows, vec, product, verify


def oracle(p,a,sample,d):
    q,l,u,x,y=sample
    if any(verify(p,a,sample,x,y)):
        raise ValueError("the planted point does not satisfy KKT exactly")
    # Evaluate the different point x+d, without converting it to binary64.
    x0=vec(x)
    trial=[xi+di for xi,di in zip(x0,d,strict=True)]
    if trial==x0:
        raise ValueError("no distinct feasible point")
    for ax,lo,hi in zip(product(a,trial),l,u,strict=True):
        if not F(float(lo))<=ax<=F(float(hi)):
            raise ValueError("second point is infeasible")
    qf=vec(q)
    def value(v):
        return sum(t*(c+h/2) for t,c,h in zip(v,qf,product(p,v),strict=True))
    delta=value(trial)-value(x0)
    if delta<=0:
        raise ValueError("second point must have a strictly larger objective")
    return delta


def main():
    ap=argparse.ArgumentParser()
    ap.add_argument("--lib",required=True)
    ap.add_argument("--seed",type=int,default=7035)
    ap.add_argument("--limit",type=int,default=4096)
    args=ap.parse_args()
    lib=bridge(args.lib)
    out=csv.writer(sys.stdout,lineterminator="\n")
    out.writerow(["case","n","calls","known_kkt","distinct_feasible","min_objective_delta",
                  "passed","status","normal_inf","stationarity_inf","relative_objective"])
    failures=0
    for name,sizes in PRESETS.items():
        for n in sizes:
            if n>args.limit:
                continue
            p,a,data,d=generate(name,n,args.seed,4)
            pe,ae,d=rows(p),rows(a),vec(d)
            diffs=[oracle(pe,ae,sample,d) for sample in data]
            worst=[F(0)]*3
            passed=0
            statuses=set()
            for sample,r in zip(data,run_xqp(p,a,data,1e-7,lib),strict=True):
                status,x,y,*_=r
                statuses.add(status)
                if status!="solved":
                    continue
                errors=verify(pe,ae,sample,x,y)
                worst=list(map(max,zip(worst,errors,strict=True)))
                passed+=int(max(errors)<=F(1,1000000))
            out.writerow([name,n,len(data),len(diffs),len(diffs),str(min(diffs)),passed,
                          "|".join(sorted(statuses)),*(format(float(v),".8g") for v in worst)])
            sys.stdout.flush()
            failures+=len(data)-passed
    if failures:
        raise SystemExit(f"{failures} unverified calls")


if __name__=="__main__":
    main()
