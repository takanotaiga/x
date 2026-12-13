"""Single-thread cold diagnostic, separate from uninstrumented solver scoring."""
import argparse
import csv
import ctypes as ct
import sys
from statistics import median
from time import perf_counter
import numpy as np
from scipy import sparse as sp
from cold import PRESETS,generate,bounds
from compare import bridge,Matrix

FIELDS=("wall convert matrix_copy setup vector_copy solver output_copy "
        "sparse_factor sparse_tri dense_factor dense_forward dense_back "
        "general condensed interior minres symbolic").split()


def run(lib,p,a,sample):
    q,l,u,_,_=sample
    secs=ct.c_double()
    tick=perf_counter()
    h=sp.tril(p,format="csr")
    h.sort_indices()
    pc,ac=Matrix.csr(h),Matrix.csr(a)
    convert=perf_counter()-tick
    x,y=np.empty(len(q)),np.empty(len(l))
    stats=np.empty(3,dtype=np.int32)
    ptr=lib.xqp_create(pc,ac,1e-7,ct.byref(secs))
    if not ptr:
        raise RuntimeError("create failed")
    setup=secs.value
    code=lib.xqp_solve(ptr,len(q),len(l),q.ctypes.data,l.ctypes.data,u.ctypes.data,
                       x.ctypes.data,y.ctypes.data,ct.byref(secs),stats.ctypes.data)
    solve=secs.value
    lib.xqp_destroy(ptr)
    elapsed=perf_counter()-tick
    counters=[lib.xqp_sample(k) for k in range(13)]
    hcopy,qcopy,out=counters[-3:]
    times=[elapsed,convert,hcopy,setup-hcopy,qcopy,solve-qcopy,out,*counters[:10]]
    metrics=bounds(p,a,sample,x,y)
    work=[*stats,*(lib.xqp_diagnostic(i) for i in range(3))]
    return [code,int(code==0 and max(metrics)<=1e-6),*work],times,metrics


def main():
    ap=argparse.ArgumentParser()
    ap.add_argument("--lib",required=True)
    ap.add_argument("--seed",default=11473,type=int)
    args=ap.parse_args()
    lib=bridge(args.lib)
    lib.xqp_sample.restype=ct.c_double
    out=csv.writer(sys.stdout,lineterminator="\n")
    out.writerow(["case","n","m","mu","p_nnz","a_nnz","status","pass","newton","admm",
                  "factors","ipm","sweeps","krylov",*(k+"_us" for k in FIELDS),
                  "primal","dual","complementarity","relative_gap"])
    for name,sizes in PRESETS.items():
        for n in sizes:
            p,a,sample,_=generate(name,n,args.seed)
            run(lib,p,a,sample)
            results=[run(lib,p,a,sample) for _ in range(3)]
            work,latency,metrics=zip(*results,strict=True)
            assert all(r==work[0] for r in work)
            out.writerow([name,n,a.shape[0],sample[-1],p.nnz,a.nnz,*work[0],
                          *(round(median(vals)*1e6,3) for vals in zip(*latency)),
                          *(f"{max(vals):.9g}" for vals in zip(*metrics))])
            sys.stdout.flush()


if __name__=="__main__":
    main()
