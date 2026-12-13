"""CPU-only support-feasibility diagnostic. No solver defaults changed."""
import argparse
import csv
import ctypes as ct
from functools import partial
import multiprocessing as mp
import resource
import sys
from time import perf_counter
import numpy as np
from scipy import sparse as sp
from compare import Matrix,bridge,run_xqp,run_osqp,run_piqp,run_proxqp
from support_cases import TASKS,Audit,generate

RUN={"v16":run_xqp, **{f"osqp_{k}":partial(run_osqp,interval=k) for k in (1,5,10,25)},
     "piqp":run_piqp,"proxqp":run_proxqp}
DENSE={"piqp_dense":partial(run_piqp,dense=True),"proxqp_dense":partial(run_proxqp,dense=True)}
PROBES=("oracle1","oracle2","causal2")
HEADER=("family n solver repeat status certified wall_us native_us setup_us predict_us "
        "build_us correct_us normal_entries factor_entries primal_inf dual_inf normal_inf "
        "complementarity_inf objective_gap target_nnz nnz correct_signed false_signed "
        "missed_signed first_equal stable_from adds drops hits8 hits32").split()


def load_probe(path):
    lib=ct.CDLL(path)
    ptr=ct.c_void_p
    lib.probe.argtypes=[Matrix,Matrix,ptr,ptr,ptr,ptr,ct.c_int,ptr,ptr,ptr,ptr]
    lib.probe.restype=ct.c_int
    return lib


def run_probe(p,a,sample,tag,lib):
    # No witness argument in this adapter, just q,l,u. For oracle1/2 only,
    # the privileged labels arrive in a separate caller-prepared vector.
    q,l,u,label=sample
    lower=sp.tril(p,format="csr")
    lower.sort_indices()
    x,y=np.empty(len(q)),np.empty(len(l))
    stats=np.zeros(6)
    trace=None if label is not None else np.empty((64,len(l)),dtype=np.int8)
    code=lib.probe(Matrix.csr(lower),Matrix.csr(a),q.ctypes.data,l.ctypes.data,u.ctypes.data,
                   None if label is None else label.ctypes.data,int(tag[-1]),
                   x.ctypes.data,y.ctypes.data,None if trace is None else trace.ctypes.data,
                   stats.ctypes.data)
    status=("candidate","input","unstable","factor","nonfinite","exception")[code]
    return status,x.copy(),y.copy(),stats,trace


def support(label,trace):
    hits=np.sum((trace==label)&(label!=0),axis=1)
    actual=np.count_nonzero(trace[-1])
    target=np.count_nonzero(label)
    equal=(trace==label).all(axis=1)
    good,bad=np.flatnonzero(equal),np.flatnonzero(~equal)
    prior=np.vstack((np.zeros_like(label),trace[:-1]))
    adds=np.sum((prior!=trace)&(trace!=0))
    drops=np.sum((prior!=trace)&(prior!=0))
    return [target,actual,hits[-1],actual-hits[-1],target-hits[-1],
            good[0]+1 if len(good) else "",(bad[-1]+2 if len(bad) else 1) if equal[-1] else "",
            adds,drops,hits[7],hits[31]]


def worker(sender,p,a,q,l,u,tag,provided,opts):
    try:
        resource.setrlimit(resource.RLIMIT_AS,(2<<30,2<<30))
        if tag in PROBES:
            lib=load_probe(opts.probe)
        elif tag=="v16":
            lib=bridge(opts.xqp)
        else:
            lib=None
        trial=(q,l,u,None,None)
        numbered=[]
        for rep in (-1,0,1,2):
            if tag in PROBES:
                start=perf_counter()
                status,x,y,stats,trace=run_probe(p,a,(q,l,u,provided),tag,lib)
                wall=perf_counter()-start
                native=[sum(stats[:4]),*stats[:4]]
                fill=list(stats[4:])
            else:
                runner=(RUN|DENSE)[tag]
                start=perf_counter()
                (record,)=list((s,x.copy(),y.copy(),setup,solve)
                       for s,x,y,setup,solve,_,_ in runner(p,a,[trial],1e-8,lib))
                wall=perf_counter()-start
                status,x,y,setup,solve=record
                trace=None
                native=[setup+solve,setup]
                fill=["",""]
            if rep>=0:
                times=[format(v*1e6,".10g") for v in (wall,*native)]
                timed=times+[""]*(6-len(times))+fill
                numbered.append([rep,status,timed,x,y,trace])
        sender.send(numbered)
    except Exception as e:
        sender.send(type(e).__name__+":"+str(e)[:100])
    finally:
        sender.close()


def main():
    ap=argparse.ArgumentParser()
    ap.add_argument("--probe",required=True)
    ap.add_argument("--xqp",required=True)
    opts=ap.parse_args()
    out=csv.writer(sys.stdout,lineterminator="\n")
    out.writerow(HEADER)
    ctx=mp.get_context("fork")
    for i,(family,n) in enumerate(TASKS):
        p,a,sample,g,shift=generate(family,n)
        audit=Audit(p,a,sample,g,shift)
        q,l,u,_,truth=sample
        label=np.sign(truth).astype(np.int8)
        tags=list(RUN)+list(PROBES)+(list(DENSE) if family.startswith("dense") else [])
        k=(i*3)%len(tags)
        for tag in tags[k:]+tags[:k]:
            rx,tx=ctx.Pipe(duplex=False)
            provided=label if tag.startswith("oracle") else None
            proc=ctx.Process(target=worker,args=(tx,p,a,q,l,u,tag,provided,opts))
            proc.start()
            tx.close()
            if not rx.poll(10):
                proc.kill()
                results="timeout"
            else:
                try:
                    results=rx.recv()
                except EOFError:
                    results="worker_exit"
            rx.close()
            proc.join()
            if isinstance(results,str):
                out.writerow([family,n,tag,"",results,0]+[""]*(len(HEADER)-6))
            else:
                for rep,status,timed,x,y,trace in results:
                    ok=False
                    errors=[""]*5
                    if status in ("solved","candidate"):
                        ok,errors=audit.check(x,y)
                        errors=[format(value,".9g") for value in errors]
                    if trace is not None and status in ("candidate","factor","nonfinite"):
                        metrics=support(label,trace)
                    else:
                        metrics=[np.count_nonzero(label)]+[""]*10
                    row=[family,n,tag,rep,status,int(ok),*timed,*errors,*metrics]
                    assert len(row)==len(HEADER)
                    out.writerow(row)
            sys.stdout.flush()


if __name__=="__main__":
    main()
