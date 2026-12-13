"""Rational checks on entire changing-vector sequences, not just the endpoint."""
import argparse
import csv
from fractions import Fraction as F
import sys
from compare import bridge,run_xqp
from gap_check import check_curvature,gap
from sequence import PRESETS,generate
from structural_check import rows,vec,product


def faces(a,sample,x,y):
    l,u=map(vec,sample[1:3])
    near=F(1,1000000)
    for z,v,lo,hi in zip(product(a,vec(x)),vec(y),l,u,strict=True):
        # Ignore ambiguous endpoints; count robust switches only.
        if abs(z-lo)<=near and v < -10*near:
            yield -1
        elif abs(z-hi)<=near and v > 10*near:
            yield 1
        elif lo+10*near<z<hi-10*near and abs(v)<=near:
            yield 0
        else:
            yield None


def main():
    ap=argparse.ArgumentParser()
    ap.add_argument("--lib",required=True)
    ap.add_argument("--seed",type=int,required=True)
    args=ap.parse_args()
    lib=bridge(args.lib)
    out=csv.writer(sys.stdout,lineterminator="\n")
    out.writerow(["case","n","calls","passed","status","normal_inf","stationarity_inf",
                  "relative_gap","predicted","steps_with_changes","min_changes","total_changes",
                  "steps_with_coupled_changes","min_coupled_changes","coupled_changes"])
    failures=0
    for name,sizes in PRESETS.items():
        for n in sizes:
            p,a,data,g=generate(name,n,args.seed,6)
            check_curvature(p,g,data[0][-1])
            pe,ae=rows(p),rows(a)
            passed=predicted=0
            worst=[F(0)]*3
            statuses=set()
            changes,coupled=[],[]
            prev=None
            for k,(sample,r) in enumerate(zip(data,run_xqp(p,a,data,1e-7,lib),strict=True)):
                status,x,y,*_=r
                predicted+=int(lib.xqp_prediction()==1)
                statuses.add(status)
                if status!="solved":
                    prev=None
                    continue
                errors=gap(pe,ae,sample,x,y)
                worst=list(map(max,zip(worst,errors,strict=True)))
                passed+=int(max(errors)<=F(1,1000000))
                current=list(faces(ae,sample,x,y))
                if prev is not None:
                    rows_changed=[j for j,(a0,a1) in enumerate(zip(prev,current,strict=True))
                                  if a0 is not None and a1 is not None and a0!=a1]
                    changes.append(len(rows_changed))
                    coupled.append(sum(len(ae[j])>1 for j in rows_changed))
                prev=current
            def stats(values):
                return sum(int(v>0) for v in values),min(values,default=0),sum(values)
            out.writerow([name,n,len(data),passed,"|".join(sorted(statuses)),
                          *(format(float(v),".8g") for v in worst),predicted,*stats(changes),*stats(coupled)])
            sys.stdout.flush()
            failures+=len(data)-passed
    if failures:
        raise SystemExit(f"{failures} unverified calls")


if __name__=="__main__":
    main()
