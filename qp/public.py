"""Original-coordinate, one-problem-at-a-time checks of Maros–Mészáros QPs."""
import argparse
import csv
import hashlib
from pathlib import Path
import sys
from statistics import median
from zipfile import ZipFile

from compare import bridge, run_xqp, run_osqp, run_piqp, run_proxqp, norm
import numpy as np
from scipy.io import loadmat

DATA_COMMIT = "afa738d9a66aca7f5ae223034c72f2e9c6866aff"
OBJECTIVES_SHA256 = "cde81a616bbcb6379190ce845295be034c6676ca247e4484d5d8b7ead0daf4ce"


def load(archive, objectives, limit, only):
    table = Path(objectives).read_bytes()
    if hashlib.sha256(table).hexdigest() != OBJECTIVES_SHA256:
        raise ValueError("unrecognized objective table")
    refs = {}
    for line in table.decode("latin1").splitlines():
        f = line.split()
        if len(f)==7 and f[1].isdigit() and f[2].isdigit():
            refs[f[0].upper()] = float(f[-1])
    with ZipFile(archive) as z:
        if z.comment.decode() != DATA_COMMIT:
            raise ValueError("unexpected archive revision")
        for path in sorted(z.namelist()):
            if not path.endswith(".mat"):
                continue
            name = Path(path).stem
            if only and name not in only:
                continue
            data = loadmat(z.open(path),spmatrix=True)
            if int(data["n"].item()) > limit:
                continue
            p,a = [data[key].astype(np.float64).tocsr() for key in ("P","A")]
            if (p != p.T).nnz:
                raise ValueError(f"{name} has nonsymmetric P")
            q,l,u = [data[key].astype(np.float64).reshape(-1) for key in ("q","l","u")]
            l[l < -9e19] = -np.inf
            u[u > 9e19] = np.inf
            keep = np.isfinite(l) | np.isfinite(u)
            a = a[keep].tocsr()
            for mat in (p,a):
                mat.sum_duplicates()
                mat.eliminate_zeros()
                mat.sort_indices()
            key = name.replace("_","")
            yield name,p,a,(q,l[keep],u[keep],float(data["r"].item()),refs[key])


def errors(p,a,data,x,y):
    q,l,u,constant,truth = data
    if not np.all(np.isfinite(x)) or not np.all(np.isfinite(y)):
        return [float("inf")]*5
    px, ax, aty = p@x, a@x, a.T@y
    primal = norm(ax-np.clip(ax,l,u)) / (1+norm(ax))
    dual = norm(px+q+aty) / (1+max(norm(px),norm(q),norm(aty)))
    edge = np.where(y>=0,u,l)
    # Roundoff at an absent endpoint is checked separately by distance
    # to the signed normal cone. Never multiply by infinity.
    support = np.where(np.isfinite(edge),edge,0.)
    normal = norm(ax-np.clip(ax+y,l,u)) / (1+norm(ax))
    primal_obj = float(x@(.5*px+q)) + constant
    dual_obj = -.5*float(x@px) - float(support@y) + constant
    gap = abs(primal_obj-dual_obj)/(1+max(abs(primal_obj),abs(dual_obj)))
    objective = abs(primal_obj-truth)/(1+abs(truth))
    return [primal,dual,normal,gap,objective]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--archive",required=True)
    ap.add_argument("--objectives",required=True)
    ap.add_argument("--lib",required=True)
    ap.add_argument("--limit",type=int,default=256)
    ap.add_argument("--cases",nargs="+")
    ap.add_argument("--repeats",type=int,default=3)
    ap.add_argument("--tol",type=float,default=1e-7)
    ap.add_argument("--gate",type=float,default=1e-6)
    ap.add_argument("--solvers",nargs="+",default=["xqp","osqp","piqp","proxqp"])
    args = ap.parse_args()
    lib = bridge(args.lib)
    methods = dict(xqp=run_xqp,osqp=run_osqp,piqp=run_piqp,proxqp=run_proxqp)
    out = csv.writer(sys.stdout,lineterminator="\n")
    out.writerow(["case","n","m","solver","status","passed","total","native_us","setup_us",
                  "solve_us","binding_us","primal","dual","normal","gap","objective","work"])
    for name,p,a,data in load(args.archive,args.objectives,args.limit,args.cases):
        runs = {tag:[] for tag in args.solvers}
        for r in range(-1,args.repeats):
            keys = args.solvers
            start = r%len(keys)
            for tag in keys[start:]+keys[:start]:
                try:
                    result, = methods[tag](p,a,[data],args.tol,lib)
                    status,x,y,setup,solve,wall,stats = result
                    err = errors(p,a,data,x,y)
                    valid = status=="solved" and np.all(np.isfinite(err)) and max(err)<=args.gate
                except (ValueError,RuntimeError,ArithmeticError) as ex:
                    status,valid,err = type(ex).__name__,False,[float("inf")]*5
                    setup = solve = wall = float("nan")
                    stats = []
                if r >= 0:
                    runs[tag].append((status,valid,err,setup,solve,wall,stats))
        for tag,series in runs.items():
            us = [median(v)*1e6 for v in zip(*[(d+e,d,e,f) for _,_,_,d,e,f,_ in series])]
            worst = np.max([item[2] for item in series],axis=0)
            out.writerow([name,p.shape[0],a.shape[0],tag,"|".join(sorted({r[0] for r in series})),
                          sum(int(r[1]) for r in series),len(series),
                          *(format(v,".7g") for v in [*us,*worst]),
                          ":".join(map(str,series[0][-1]))])
        sys.stdout.flush()


if __name__ == "__main__":
    main()
