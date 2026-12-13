"""Re-evaluate sparse solutions in original indexing using rational arithmetic."""
import argparse
from fractions import Fraction as F

from structure import PRESETS, bridge, fixture, run_xqp


def rows(mat):
    return [
        [(int(mat.indices[k]),F(float(mat.data[k]))) for k in range(mat.indptr[i],mat.indptr[i+1])]
        for i in range(mat.shape[0])
    ]


def vec(a):
    return [F(float(v)) for v in a]


def product(mat,x):
    return [sum((t*x[j] for j,t in row),start=F(0)) for row in mat]


def verify(p,a,sample,x,y):
    q,lo,hi,truth,_ = sample
    q,x,y,truth = map(vec,(q,x,y,truth))
    px,ax = product(p,x),product(a,x)
    dual = [p0+q0 for p0,q0 in zip(px,q)]
    rp = F(0)
    for i,row in enumerate(a):
        for j,c in row:
            dual[j] += c*y[i]
        # Interval projection also checks the multiplier sign.
        proj = ax[i]+y[i]
        if lo[i]!=-float("inf"):
            proj = max(proj,F(float(lo[i])))
        if hi[i]!=float("inf"):
            proj = min(proj,F(float(hi[i])))
        rp = max(rp,abs(ax[i]-proj))
    def value(x,hx):
        return sum(xi*(qi+pi/2) for xi,qi,pi in zip(x,q,hx))
    objective = value(truth,product(p,truth))
    return (rp,max(map(abs,dual)),abs(value(x,px)-objective)/(1+abs(objective)))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--lib",required=True)
    ap.add_argument("--seed",type=int,default=913371)
    suite = ap.add_mutually_exclusive_group()
    suite.add_argument("--breadth",action="store_true")
    suite.add_argument("--stress",action="store_true")
    ap.add_argument("--all-sizes",action="store_true")
    args = ap.parse_args()
    presets, make = PRESETS, fixture
    if args.breadth:
        from breadth import PRESETS as presets, fixture as make
    if args.stress:
        from stress import PRESETS as presets, fixture as make
    lib = bridge(args.lib)
    failures = 0
    print("case,n,checks,failed,normal_inf,stationarity_inf,relative_objective")
    groups = [(kind,n) for kind,sizes in presets.items()
              for n in (sizes if args.all_sizes else sizes[:1])]
    for kind,n in groups:
        p,a,samples = make(kind,n,args.seed,4)
        pe,ae = rows(p),rows(a)
        worst = [F(0)]*3
        failed = 0
        for sample,result in zip(samples,run_xqp(p,a,samples,1e-7,lib),strict=True):
            status,x,y,*_ = result
            if status!="solved":
                failed += 1
                continue
            e = verify(pe,ae,sample,x,y)
            worst = list(map(max,zip(worst,e)))
            failed += int(max(e) > F(1,1000000))
        print(kind,n,len(samples),failed,*(format(float(r),".8g") for r in worst),sep=",")
        failures += failed
    if failures:
        raise SystemExit("one or more structural checks failed")


if __name__ == "__main__":
    main()
