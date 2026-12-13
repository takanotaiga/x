"""Sparse structural QPs, deliberately scrambled; planted KKT witnesses."""
import argparse
import csv
import functools
import multiprocessing as mp
import resource
import sys
from statistics import median

from compare import bridge,run_xqp,run_osqp,run_piqp,run_proxqp,check
import numpy as np
from scipy import sparse as sp

PRESETS = {
    "pairs": (128,512,4096,16384,65536),
    "partition": (144,720),
    "chain": (128,512),
    "tree": (128,512),
    "control": (128,512),
    "grid": (144,529),
    "network": (128,512),
}


def differences(n,src,dst):
    cols = np.stack([src,dst],axis=1).reshape(-1)
    rows = np.repeat(np.arange(len(src)),2)
    return sp.csr_matrix((np.tile([1.,-1.],len(src)), (rows,cols)),shape=(len(src),n))


def fixture(kind,n,seed,steps):
    rng = np.random.default_rng(seed)
    eye = sp.eye(n,format="csr")
    eq = None
    if kind == "pairs":
        # Unpermuted, same non-local topology and Hessian as locality.cpp.
        half = eye[:n//2,:n//2]
        a = sp.hstack((half,half),format="csr")
        p = sp.bmat([[2*half,-.5*half],[-.5*half,2*half]],format="csr")
    elif kind == "partition":
        # Distinct SPD 2x2 blocks and signed strips; shuffle all variables.
        half = n//2
        b = sp.diags(rng.uniform(-.35,.35,half))
        d1,d2 = (sp.diags(rng.uniform(.9,2.1,half)) for _ in range(2))
        p = sp.bmat([[d1,b],[b,d2]],format="csr")
        coeff = rng.uniform(.2,1.2,n)*rng.choice([-1.,1.],n)
        a = sp.hstack((sp.diags(coeff[:half]),sp.diags(coeff[half:])),format="csr")
        eq = np.arange(half)%4==0
    elif kind == "grid":
        side = int(np.sqrt(n))
        assert side*side == n
        points = np.arange(n).reshape(side,side)
        edge = differences(n,np.r_[points[1:].ravel(),points[:,1:].ravel()],
                            np.r_[points[:-1].ravel(),points[:,:-1].ravel()])
        p = eye + 0.2*edge.T@edge
        a = eye
    else:
        child = np.arange(1,n)
        parent = rng.integers(0,child) if kind=="tree" else child-1
        edge = differences(n,child,parent)
        p = eye + .2*edge.T@edge
        if kind == "tree":
            a = edge
        elif kind == "chain":
            a = edge
            eq = np.arange(a.shape[0])%4 == 0
        elif kind == "control":
            stages = n//2 - 1
            dynamics = sp.csr_matrix((np.tile([-.95,-1.,1.],stages),
                2*np.repeat(np.arange(stages),3)+np.tile([0,1,2],stages),3*np.arange(stages+1)),
                shape=(stages,n))
            a = sp.vstack((dynamics,eye[1::2]),format="csr")
            eq = np.arange(a.shape[0]) < stages
        elif kind == "network":
            # Random degree-3 constraint graph plus one dense coupling row.
            cols = rng.integers(0,n,3*n)
            g = sp.csr_matrix((rng.uniform(-.5,.5,3*n),cols,3*np.arange(n+1)),shape=(n,n))
            dense = sp.csr_matrix(rng.standard_normal((1,n))/np.sqrt(n))
            a = sp.vstack((eye+g,dense),format="csr")
            eq = np.arange(n+1)%9 == 0
        else:
            raise ValueError(kind)
    if kind!="pairs":
        order = rng.permutation(n)
        p = p.tocsr()[order][:,order].tocsr()
        if kind!="grid":
            a = a[:,order].tocsr()
    for mat in (p,a):
        mat.sum_duplicates()
        mat.eliminate_zeros()
        mat.sort_indices()
    m = a.shape[0]
    if eq is None:
        eq = np.ones(m,dtype=bool)
    x0 = rng.uniform(-1,1,n)
    dx = rng.uniform(-.1,.1,n)
    y0 = rng.uniform(-.6,.6,m)
    samples = []
    for k in range(steps):
        x = x0 + np.sin(.7*k)*dx
        y = y0 * (1.+.15*np.sin(.43*k))
        if kind=="grid":
            # Fixed box, changing active set.
            drive = 1.25*x0 + .35*np.cos(.9*k+np.arange(n))
            x = np.clip(drive,-1,1)
            y = drive-x
            lo,hi = -np.ones(n),np.ones(n)
        else:
            # Change the active subset while maintaining exact witnesses.
            y[(~eq) & ((np.arange(m)+k)%5 >= 2)] = 0.
            b = a@x
            lo,hi = b-(~eq & (y>=0)), b+(~eq & (y<=0))
        q = -(p@x+a.T@y)
        sample = q,lo,hi,x,y
        assert max(check(p,a,sample,x,y)) < 1e-11
        samples.append(sample)
    return p,a,samples


def worker(conn,kind,n,tag,args,make,extra,verify):
    try:
        ceiling = args.memory_mib*1024*1024
        resource.setrlimit(resource.RLIMIT_AS,(ceiling,ceiling))
        if tag == "prior" and not args.prior_lib:
            raise ValueError("pass --prior-lib with solver prior")
        lib = bridge(args.prior_lib if tag=="prior" else args.lib) if tag in ("xqp","prior") else None
        if tag.startswith("osqp_"):
            run = functools.partial(run_osqp,interval=int(tag[5:]))
        else:
            run = {"xqp":run_xqp,"prior":run_xqp,"piqp":run_piqp,"proxqp":run_proxqp,**extra}[tag]
        p,a,samples = make(kind,n,args.seed,args.updates+1)
        records = [[],[]]
        for r in range(-args.warmups,args.repeats):
            for k,(status,x,y,setup,solve,wall,stats) in enumerate(run(p,a,samples,args.tol,lib)):
                e = verify(p,a,samples[k],x,y)
                if not np.all(np.isfinite(e)):
                    e = [float("inf")]*4
                if r>=0:
                    valid = status=="solved" and max(e)<=args.gate
                    records[int(k>0)].append((valid,status,setup,solve,wall,e))
        result = []
        for data in (records if args.updates else records[:1]):
            us = [median(v)*1e6 for v in zip(*[(d+e,d,e,f) for _,_,d,e,f,_ in data])]
            worst = np.max([r[-1] for r in data],axis=0).tolist()
            result.append([a.shape[0],"|".join(sorted({r[1] for r in data})),
                           sum(int(r[0]) for r in data),len(data),
                           *(format(v,".7g") for v in [*us,*worst])])
            if args.period:
                # Sum native times in sequence order before taking medians.
                times=[v[2]+v[3] for v in data]
                stride=len(times)//args.repeats
                series=[sum(times[j:j+stride]) for j in range(0,len(times),stride)]
                result[-1].extend(format(t*1e6,".7g") for t in [median(series),max(times)])
        conn.send(result)
    except Exception as ex:
        conn.send(type(ex).__name__+":"+str(ex)[:140])
    finally:
        conn.close()


def main(presets=PRESETS,make=fixture,extra=None,verify=check,objective="objective"):
    extra = extra or {}
    ap = argparse.ArgumentParser()
    ap.add_argument("--lib",required=True)
    ap.add_argument("--period",action="store_true",help="include sequence totals and slowest call")
    ap.add_argument("--prior-lib",help="optional second xqp shared library; add prior to --solvers")
    ap.add_argument("--cases",nargs="+",choices=presets,default=list(presets))
    ap.add_argument("--solvers",nargs="+",default=["xqp","osqp_1","osqp_5","osqp_10","osqp_25","piqp","proxqp",*extra])
    ap.add_argument("--seed",type=int,default=18403)
    ap.add_argument("--updates",type=int,default=3,help="zero for a cold-only run")
    ap.add_argument("--warmups",type=int,default=1)
    ap.add_argument("--minimum",type=int,default=1)
    ap.add_argument("--repeats",type=int,default=3)
    ap.add_argument("--tol",type=float,default=1e-7)
    ap.add_argument("--gate",type=float,default=1e-6)
    ap.add_argument("--timeout",type=float,default=10.)
    ap.add_argument("--memory-mib",type=int,default=2048)
    ap.add_argument("--limit",type=int,default=65536)
    args = ap.parse_args()
    if args.repeats<1 or args.warmups<0 or args.updates<0:
        ap.error("need positive repeats and nonnegative warmups and updates")
    out = csv.writer(sys.stdout,lineterminator="\n")
    out.writerow(["case","n","solver","phase","m","status","passed","total",
                  "native_us","setup_us","solve_update_us","binding_us",
                  "primal","dual","complementarity",objective] +
                 (["phase_sum_us","slowest_us"] if args.period else []))
    ctx = mp.get_context("fork")
    for kind in args.cases:
        for n in presets[kind]:
            if not args.minimum <= n <= args.limit:
                continue
            tags = args.solvers
            first = (n+len(kind))%len(tags)
            for tag in tags[first:]+tags[:first]:
                receiver,sender = ctx.Pipe(duplex=False)
                proc = ctx.Process(target=worker,args=(sender,kind,n,tag,args,make,extra,verify))
                proc.start()
                sender.close()
                proc.join(args.timeout)
                if proc.is_alive():
                    proc.kill()
                    proc.join()
                    data = "timeout"
                else:
                    try:
                        data = receiver.recv()
                    except EOFError:
                        data = f"exit_{proc.exitcode}"
                receiver.close()
                phases = ("cold","warm") if args.updates else ("cold",)
                for j,phase in enumerate(phases):
                    count = args.repeats*(args.updates if j else 1)
                    row = ["",data,0,count]+[""]*(10 if args.period else 8) if isinstance(data,str) else data[j]
                    out.writerow([kind,n,tag,phase,*row])
                sys.stdout.flush()


if __name__ == "__main__":
    main()
