"""Exactly one AFFINE_PROTOCOL.md campaign. Native timers plus full CSR wall."""
import argparse
import csv
import ctypes as ct
from functools import partial
import multiprocessing as mp
import os
import resource
import signal
import sys
from time import perf_counter,perf_counter_ns

import numpy as np
from scipy import sparse as sp
import osqp,piqp,proxsuite,scipy
from compare import Matrix,run_osqp,run_piqp,run_proxqp
from affine_cases import TASKS,fingerprint,generate

NATIVE=("v16","v16_cold","affine")
REF={**{f"osqp_{k}":partial(run_osqp,interval=k) for k in (1,5,10,25)},
     "piqp":run_piqp,"proxqp":run_proxqp,
     "piqp_dense":partial(run_piqp,dense=True),"proxqp_dense":partial(run_proxqp,dense=True)}
LABELS=("solved","primal_infeasible","dual_infeasible","limit","numerical","profile_limit")
ROUTES=("bypass","refused","fallback","reduced","fixed","farkas","recession")
COLS=("id family n equalities method repeat status certified wall_ns native_us route removed "
      "retained_rows factors split_steps primal dual normal signed_comp relative_width "
      "lower upper alpha model_sha256 point_sha256").split()


def methods(family,index):
    tags=list(NATIVE)+[k for k in REF if family=="dense" or not k.endswith("_dense")]
    start=(3*index)%len(tags)
    return tags[start:]+tags[:start]


def load_native(path):
    lib=ct.CDLL(path)
    ptr=ct.c_void_p
    lib.trial.argtypes=[Matrix,Matrix,ptr,ptr,ptr,ct.c_int,ct.c_double,ptr,ptr,ptr,ptr]
    lib.trial.restype=ct.c_int
    return lib


def native(lib,p,a,q,l,u,method):
    lower=sp.tril(p,format="csr")
    lower.sort_indices()
    x,y=np.empty(len(q)),np.empty(len(l))
    stats=np.zeros(5,dtype=np.int32)
    secs=ct.c_double()
    code=lib.trial(Matrix.csr(lower),Matrix.csr(a),q.ctypes.data,l.ctypes.data,u.ctypes.data,
                   NATIVE.index(method),1e-8,x.ctypes.data,y.ctypes.data,stats.ctypes.data,ct.byref(secs))
    if code<0:
        raise RuntimeError(f"native error {code}")
    return LABELS[code],x.copy(),y.copy(),secs.value,stats


def reference(p,a,q,l,u,method):
    run=REF[method]
    (item,)=list((status,x.copy(),y.copy(),setup+solve,None)
                 for status,x,y,setup,solve,_,_ in run(p,a,[(q,l,u,None,None)],1e-8,None))
    return item


def worker(sender,model,method,path):
    try:
        resource.setrlimit(resource.RLIMIT_AS,(2<<30,2<<30))
        run=partial(native,load_native(path)) if method in NATIVE else reference
        records=[]
        for rep in (-1,0,1,2):
            t0=perf_counter_ns()
            record=run(*model,method)
            elapsed=perf_counter_ns()-t0
            if rep>=0:
                records.append((rep,elapsed,record))
        sender.send(records)
    except Exception as ex:
        sender.send(type(ex).__name__+":"+str(ex)[:96])
    finally:
        sender.close()


def expire(signum,frame):
    raise TimeoutError("solver packet deadline")


def packet(ctx,model,method,path):
    rx,tx=ctx.Pipe(duplex=False)
    proc=ctx.Process(target=worker,args=(tx,model,method,path))
    proc.start()
    tx.close()
    # Worker load, one warmup, three fresh solves and packet transfer.
    # The outer campaign watchdog is independent of each packet timer.
    signal.setitimer(signal.ITIMER_REAL,10)
    try:
        result=rx.recv()
    except TimeoutError:
        result="timeout"
        if proc.is_alive():
            proc.kill()
    except EOFError:
        result="worker_exit"
    finally:
        signal.setitimer(signal.ITIMER_REAL,0)
        rx.close()
        proc.join()
    return result


def main():
    if not __debug__:
        raise RuntimeError("Do not disable independent checks with -O")
    ap=argparse.ArgumentParser()
    ap.add_argument("--lib",required=True)
    opts=ap.parse_args()
    assert len(os.sched_getaffinity(0))==1
    assert all(os.environ.get(t)=="1" for t in ("OMP_NUM_THREADS","MKL_NUM_THREADS","OPENBLAS_NUM_THREADS"))
    versions=[p.__version__ for p in (np,scipy,osqp,piqp,proxsuite)]
    assert versions==["2.5.5","1.18.1","1.1.3","0.8.1","0.8.4"],versions
    print("affinity",sorted(os.sched_getaffinity(0)),"versions",versions,file=sys.stderr,flush=True)
    ctx=mp.get_context("fork")
    signal.signal(signal.SIGALRM,expire)
    out=csv.writer(sys.stdout,lineterminator="\n")
    out.writerow(COLS)
    started=perf_counter()
    packets=0
    for index,(family,n,kind) in enumerate(TASKS):
        model,audit=generate(index)
        print(index,"n",n,"m",model[1].shape[0],"rank(P)",audit.rank,
              "sha256",audit.sha,file=sys.stderr,flush=True)
        for method in methods(family,index):
            packets+=1
            results=packet(ctx,model,method,opts.lib)
            if isinstance(results,str):
                out.writerow([index,family,n,kind,method,"",results,0]+[""]*15+[audit.sha,""])
            else:
                for rep,elapsed,(status,x,y,native_seconds,stats) in results:
                    ok,errors=audit.check(x,y)
                    if stats is None:
                        work=[""]*5
                    elif method=="affine":
                        work=[ROUTES[stats[0]],*stats[1:].tolist()]
                    else:
                        work=["base","","",*stats[3:].tolist()]
                    row=[index,family,n,kind,method,rep,status,int(status=="solved" and ok),
                         elapsed,format(native_seconds*1e6,".12g"),*work,*errors,audit.sha,fingerprint(x,y)]
                    assert len(row)==len(COLS)
                    out.writerow(row)
            sys.stdout.flush()
    print("COMPLETE packets",packets,"seconds",format(perf_counter()-started,".6f"),
          file=sys.stderr,flush=True)


if __name__=="__main__":
    main()
