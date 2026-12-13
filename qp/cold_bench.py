"""Measured cold-only comparisons, with setup and adapter wall time."""
import argparse
import csv
from functools import partial
import multiprocessing as mp
import resource
import sys
from time import perf_counter
import numpy as np
from cold import PRESETS,generate,bounds
from compare import bridge,run_xqp,run_osqp,run_piqp,run_proxqp

RUN={"xqp":run_xqp,"prior":run_xqp,
     **{f"osqp_{k}":partial(run_osqp,interval=k) for k in (1,5,10,25)},
     "piqp":run_piqp,"proxqp":run_proxqp}
DENSE={"piqp_dense":partial(run_piqp,dense=True),
       "proxqp_dense":partial(run_proxqp,dense=True)}
HEADER=("case n solver repeat status passed native_us setup_us solve_us binding_us "
        "wall_us primal dual complementarity relative_gap split_steps split_solved "
        "split_resets factors").split()


def worker(sender,name,n,solver,args):
    try:
        resource.setrlimit(resource.RLIMIT_AS,(2<<30,2<<30))
        lib=bridge(args.lib if solver=="xqp" else args.prior_lib) if solver in ("xqp","prior") else None
        p,a,sample,_=generate(name,n,args.seed)
        results=[]
        run=(RUN|DENSE)[solver]
        for rep in (-1,0,1,2):
            # Re-create, convert and destroy on every call. Copy mutable
            # output buffers for the check, consistently on every adapter.
            t0=perf_counter()
            records=[(status,x.copy(),y.copy(),setup,solve,binding,stats)
                     for status,x,y,setup,solve,binding,stats in run(p,a,[sample],1e-7,lib)]
            elapsed=perf_counter()-t0
            (status,x,y,setup,solve,binding,stats),=records
            errors=bounds(p,a,sample,x,y)
            if not np.isfinite(errors).all():
                errors=[float("inf")]*4
            ok=status=="solved" and max(errors)<=1e-6
            if rep>=0:
                diagnostics=[""]*4
                if lib:
                    diagnostics=[*(lib.xqp_diagnostic(i) for i in (6,7,8)),stats[-1]]
                results.append([rep,status,int(ok),*(f"{v*1e6:.9g}" for v in
                              (setup+solve,setup,solve,binding,elapsed)),
                              *(f"{v:.9g}" for v in errors),*diagnostics])
        sender.send(results)
    except Exception as ex:
        sender.send(type(ex).__name__+":"+str(ex)[:128])
    finally:
        sender.close()


def main():
    ap=argparse.ArgumentParser()
    ap.add_argument("--lib",required=True)
    ap.add_argument("--prior-lib",required=True)
    ap.add_argument("--seed",required=True,type=int)
    args=ap.parse_args()
    ctx=mp.get_context("fork")
    out=csv.writer(sys.stdout,lineterminator="\n")
    out.writerow(HEADER)
    for i,(name,sizes) in enumerate(PRESETS.items()):
        tags=list(RUN)+(list(DENSE) if name.startswith("dense") else [])
        for j,n in enumerate(sizes):
            first=(3*i+j)%len(tags)
            for solver in tags[first:]+tags[:first]:
                rx,tx=ctx.Pipe(duplex=False)
                p=ctx.Process(target=worker,args=(tx,name,n,solver,args))
                p.start()
                tx.close()
                p.join(6)
                if p.is_alive():
                    p.kill()
                    p.join()
                    rows="timeout"
                else:
                    try:
                        rows=rx.recv()
                    except EOFError:
                        rows=f"exit_{p.exitcode}"
                rx.close()
                if isinstance(rows,str):
                    rows=[["",rows,0]+[""]*(len(HEADER)-6)]
                for row in rows:
                    out.writerow([name,n,solver,*row])
                sys.stdout.flush()


if __name__=="__main__":
    main()
