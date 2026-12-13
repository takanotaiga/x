"""Serial, per-solver, bounded, native and full-sequence wall measurements."""
import argparse
import csv
from functools import partial
import multiprocessing as mp
import resource
import sys
from time import perf_counter
import numpy as np
from channels import PRESETS,generate
from compare import bridge,run_xqp,run_osqp,run_piqp,run_proxqp
from gap import bounds

RUN={"xqp":run_xqp,"prior":run_xqp,
     **{f"osqp_{k}":partial(run_osqp,interval=k) for k in (1,5,10,25)},
     "piqp":run_piqp,"proxqp":run_proxqp}
HEADER=("case n solver repeat step status passed native_us setup_us solve_update_us "
        "binding_us full_wall_us primal dual complementarity relative_gap").split()


def worker(sender,name,n,solver,args):
    try:
        resource.setrlimit(resource.RLIMIT_AS,(2<<30,2<<30))
        lib=bridge(args.lib if solver=="xqp" else args.prior_lib) if solver in ("xqp","prior") else None
        p,a,samples,_=generate(name,n,args.seed,6)
        results=[]
        for rep in (-1,0,1):
            # A complete fresh sequence. Keep copies before updating a
            # solver with mutable output buffers. Check outside the timer.
            t0=perf_counter()
            records=[(status,x.copy(),y.copy(),setup,solve,wall)
                     for status,x,y,setup,solve,wall,_ in RUN[solver](p,a,samples,1e-7,lib)]
            elapsed=perf_counter()-t0
            for k,(sample,record) in enumerate(zip(samples,records,strict=True)):
                status,x,y,setup,solve,wall=record
                errors=bounds(p,a,sample,x,y)
                if not np.isfinite(errors).all():
                    errors=[float("inf")]*4
                ok=status=="solved" and max(errors)<=1e-6
                if rep>=0:
                    results.append([rep,k,status,int(ok),*(f"{v*1e6:.9g}" for v in
                                  (setup+solve,setup,solve,wall)),f"{elapsed*1e6:.9g}" if k==5 else "",
                                  *(f"{v:.9g}" for v in errors)])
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
    tags=list(RUN)
    for i,(name,sizes) in enumerate(PRESETS.items()):
        for j,n in enumerate(sizes):
            first=(2*i+j)%len(tags)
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
                    rows=[["","",rows,0]+[""]*(len(HEADER)-7)]
                for row in rows:
                    out.writerow([name,n,solver,*row])
                sys.stdout.flush()


if __name__=="__main__":
    main()
