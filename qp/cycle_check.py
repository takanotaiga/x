"""Independent sparse rational audit of graph infeasibility certificates."""
import argparse
import csv
from fractions import Fraction as F
import math
import subprocess
import sys

STATUS = ["solved","primal_infeasible","dual_infeasible","limit","numerical","profile_limit"]
SIZES = (3,37,129,503,4099,65537)
FEASIBLE = ("balanced","slack","cut","positive_cancel")
INFEASIBLE = ("eq_up","eq_down","forward","reverse","negative_cancel","anchored",
              "three_mantissas","underflow","eq_near")
LIMITS = ("wide_lcm","exponent_span")


def fixture(n,kind):
    # An odd n makes stride floor(n/2) coprime to n. Vertex n is fixed at 0.
    nodes = [i*(n//2)%n for i in range(n)]
    if kind=="anchored":
        nodes = [n]+nodes
    q = [0.]*n
    huge = 2.**80
    if kind=="positive_cancel":
        q = [-huge]*n
        q[nodes[1]]=q[nodes[2]]=0.
    rows = []
    for t,(i,j) in enumerate(zip(nodes,nodes[1:]+nodes[:1],strict=True)):
        c = math.ldexp(-.75 if t%2 else .625,t%13-6)
        if kind=="three_mantissas":
            c = (.75,.625,.875)[t%3]
        if kind=="underflow":
            c = math.ldexp(1.,-970)
        if kind=="wide_lcm":
            c = (1.,1.+2.**-52,1.+3*2.**-52)[t%3]
        if kind=="exponent_span":
            c = math.ldexp(1.,-975 if t%2 else 975)
        b = 0.
        if t==0 and kind in ("eq_up","reverse","slack"):
            b = 1.
        if t==0 and kind in ("eq_down","forward","anchored","three_mantissas","underflow",*LIMITS):
            b = -1.
        if t==0 and kind=="eq_near":
            b = -(2.**-52)
        if kind in ("negative_cancel","positive_cancel") and t<3:
            b = [huge,1. if kind=="positive_cancel" else -1.,-huge][t]
        lo = hi = b*c
        if kind in ("forward","slack","reverse","anchored","positive_cancel"):
            if (c>0) != (kind=="reverse"):
                lo = -math.inf
            else:
                hi = math.inf
        if kind=="cut" and t==0:
            lo,hi = -math.inf,math.inf
        rows.append((i,j,c,lo,hi))
    return q,rows


def verify(q,rows,driver,budget):
    n,m = len(q),len(rows)
    lines = [f"{n} {m} {budget}"," ".join(map(str,q))]
    lines.extend(" ".join(map(str,row)) for row in rows)
    result = subprocess.run([driver],input="\n".join(lines)+"\n",text=True,
                            stdout=subprocess.PIPE,check=True,timeout=30)
    code,*values = result.stdout.split()
    status = STATUS[int(code)]
    data = [F(float(x)) for x in values]
    if status=="primal_infeasible":
        if len(data)!=m or not any(data):
            raise AssertionError("missing certificate")
        s = [F(0)]*(n+1)
        support = F(0)
        for (i,j,c,lo,hi),d in zip(rows,data,strict=True):
            if not d:
                continue
            z = F(c)*d
            s[i] += z
            s[j] -= z
            bound = hi if d>0 else lo
            if not math.isfinite(bound):
                raise AssertionError("bad ray sign at a missing bound")
            support += F(bound)*d
        if any(s[:-1]) or support>=0:
            raise AssertionError("invalid separating multiplier")
    elif status=="solved":
        if len(data)!=n+m:
            raise AssertionError("bad solution size")
        x,y = data[:n]+[F(0)],data[n:]
        # Every feasible fixture has known unconstrained minimizer -q.
        # Compare it and the normal-cone/stationarity conditions independently.
        tol = F(1,1000000)
        g = [v+F(qi) for v,qi in zip(x[:-1],q,strict=True)]+[F(0)]
        if max(map(abs,g))>tol:
            raise AssertionError("wrong unconstrained optimum")
        for (i,j,c,lo,hi),d in zip(rows,y,strict=True):
            z = F(c)*(x[i]-x[j])
            proj = z+d
            if math.isfinite(lo):
                proj = max(F(lo),proj)
            if math.isfinite(hi):
                proj = min(F(hi),proj)
            if abs(z-proj)>tol:
                raise AssertionError("invalid projection")
            g[i] += F(c)*d
            g[j] -= F(c)*d
        if max(map(abs,g[:-1]))>tol:
            raise AssertionError("invalid stationarity")
    elif status not in ("limit","numerical","profile_limit") or data:
        raise AssertionError("unexpected result or stale ray")
    return status


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--driver",required=True)
    ap.add_argument("--limit",type=int,default=max(SIZES))
    args = ap.parse_args()
    table = csv.writer(sys.stdout,lineterminator="\n")
    table.writerow(("n","case","max_profile","truth","status","verified"))
    failures = 0
    for n in SIZES:
        if n>args.limit:
            continue
        # At large sizes disallow a full saddle factor; this is a status
        # and memory-budget test, not an execution-time comparison.
        budget = 8 if n>=128 else 100000
        for name in FEASIBLE+INFEASIBLE+LIMITS:
            q,rows = fixture(n,name)
            actual = verify(q,rows,args.driver,budget)
            expected = "solved" if name in FEASIBLE else "primal_infeasible"
            verified = actual==expected
            table.writerow((n,name,budget,expected,actual,int(verified)))
            sys.stdout.flush()
            if not verified and not (name in LIMITS and actual in ("profile_limit","limit","numerical")):
                failures += 1
    if failures:
        raise SystemExit(f"{failures} unexpected status mismatches")


if __name__=="__main__":
    main()
