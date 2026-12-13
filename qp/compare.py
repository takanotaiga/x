"""Native-timer benchmark. Python creates inputs and independently checks outputs."""
import argparse
import ctypes as ct
import json
import os
import platform
import sys
import time
from collections import defaultdict
from pathlib import Path
from statistics import median

for key in ("OPENBLAS_NUM_THREADS", "MKL_NUM_THREADS", "OMP_NUM_THREADS"):
    os.environ[key] = "1"

import numpy as np
import osqp
import piqp
import scipy
from scipy import sparse as sp
from cases import SIZES, generate


def norm(v):
    return float(np.max(np.abs(v), initial=0))


def check(p,a,sample,x,y):
    """Independent original-unit KKT, signed complementarity, objective check."""
    q,l,u,truth,_ = sample
    if not np.all(np.isfinite(x)) or not np.all(np.isfinite(y)):
        return [1e300]*4
    px, ax, aty = p@x, a@x, a.T@y
    primal = norm(ax-np.clip(ax,l,u)) / (1+norm(ax))
    dual = norm(px+q+aty) / (1+max(norm(px),norm(q),norm(aty)))
    # Finite support for the sign of y; wrong signs at one-sided intervals
    # count even if the absent endpoint is infinite.
    edge = np.where(y>=0,u,l)
    slack = np.ones_like(ax)
    np.subtract(ax,edge,out=slack,where=np.isfinite(edge))
    comp = norm(y*slack) / (1+norm(y)*max(1,norm(ax)))
    obj = float(x @ (.5*px+q))
    oracle = float(truth @ (.5*(p@truth)+q))
    return [primal,dual,comp,abs(obj-oracle)/(1+abs(oracle))]


class Matrix(ct.Structure):
    _fields_ = [("rows",ct.c_int), ("ptr",ct.c_void_p), ("col",ct.c_void_p), ("val",ct.c_void_p)]

    @staticmethod
    def csr(mat):
        assert mat.indptr.dtype == mat.indices.dtype == np.int32
        assert mat.data.dtype == np.float64
        return Matrix(mat.shape[0], mat.indptr.ctypes.data, mat.indices.ctypes.data, mat.data.ctypes.data)


def bridge(path):
    lib = ct.CDLL(str(Path(path).resolve()))
    ptr, integer, real = ct.c_void_p, ct.c_int, ct.c_double
    lib.xqp_create.argtypes = [Matrix, Matrix, real, ptr]
    lib.xqp_create.restype = ptr
    lib.xqp_destroy.argtypes = [ptr]
    lib.xqp_destroy.restype = None
    lib.xqp_solve.argtypes = [ptr, integer, integer] + [ptr]*7
    lib.xqp_solve.restype = integer
    return lib


def run_xqp(p,a,samples,tol,lib):
    lower = sp.tril(p,format="csr")
    lower.sort_indices()
    pc,ac = Matrix.csr(lower), Matrix.csr(a)
    secs = ct.c_double()
    x,y,stats = np.empty(p.shape[0]), np.empty(a.shape[0]), np.empty(3,dtype=np.int32)
    tick = time.perf_counter()
    handle = lib.xqp_create(pc,ac,tol,ct.byref(secs))
    setup = secs.value
    setup_wall = time.perf_counter()-tick
    if not handle:
        raise RuntimeError("xqp setup rejected the input")
    try:
        for k,(q,l,u,_,_) in enumerate(samples):
            tick = time.perf_counter()
            code = lib.xqp_solve(handle, len(q), len(l), q.ctypes.data,l.ctypes.data,u.ctypes.data,
                                 x.ctypes.data,y.ctypes.data,ct.byref(secs),stats.ctypes.data)
            wall = time.perf_counter()-tick
            if code < 0:
                raise RuntimeError("xqp threw during solve")
            status = ["solved","primal_infeasible","dual_infeasible","limit","numerical","profile_limit"][code]
            yield status, x,y,setup if not k else 0., secs.value, wall+(0 if k else setup_wall), stats.tolist()
    finally:
        lib.xqp_destroy(handle)


def run_osqp(p,a,samples,tol,lib,interval=25):
    p,a = sp.triu(p,format="csc"),a.tocsc()
    q,l,u,*_ = samples[0]
    s = osqp.OSQP(algebra="builtin")
    tick = time.perf_counter()
    s.setup(P=p,q=q,A=a,l=l,u=u,eps_abs=tol,eps_rel=tol,verbose=False,
            max_iter=4000,polishing=False,warm_starting=True,check_termination=interval)
    assert s.solver_type == "direct"
    for k,(q,l,u,_,_) in enumerate(samples):
        if k:
            tick = time.perf_counter()
            s.update(q=q,l=l,u=u)
        r = s.solve(raise_error=False)
        wall = time.perf_counter()-tick
        i = r.info
        setup = i.setup_time if not k else 0.
        native = i.solve_time + i.polish_time + (i.update_time if k else 0.)
        yield i.status,r.x,r.y,setup,native,wall,[i.iter]


def run_piqp(p,a,samples,tol,lib,dense=False):
    q,l,u,*_ = samples[0]
    eq = l==u
    identity = a.shape[0] == a.shape[1] and (a!=sp.eye(a.shape[0])).nnz == 0
    def convert(b):
        return np.asfortranarray(b.toarray()) if dense else b.tocsc()
    def vec(q,l,u):
        if identity:
            return dict(c=q,x_l=l,x_u=u)
        d = dict(c=q)
        if eq.any():
            d.update(b=l[eq])
        if (~eq).any():
            d.update(h_l=l[~eq],h_u=u[~eq])
        return d
    mats = dict(P=convert(p))
    if not identity and eq.any():
        mats.update(A=convert(a[eq]))
    if not identity and (~eq).any():
        mats.update(G=convert(a[~eq]))
    s = piqp.DenseSolver() if dense else piqp.SparseSolver()
    st = s.settings
    st.compute_timings,st.num_threads,st.verbose = True,1,False
    st.eps_abs = st.eps_rel = st.eps_duality_gap_abs = st.eps_duality_gap_rel = tol
    for k,(q,l,u,_,_) in enumerate(samples):
        v = vec(q,l,u)
        tick = time.perf_counter()
        if not k:
            s.setup(**mats,**v)
        else:
            s.update(**v)
        code = s.solve()
        wall = time.perf_counter()-tick
        result = s.result
        i = result.info
        if identity:
            y = result.z_bu - result.z_bl
        else:
            y = np.empty(len(l))
            y[eq] = result.y
            y[~eq] = result.z_u - result.z_l
        status = "solved" if code == piqp.Status.PIQP_SOLVED else str(code)
        yield status,result.x,y,i.setup_time if not k else 0.,i.solve_time+(i.update_time if k else 0.),wall,[i.iter]


def run_proxqp(p,a,samples,tol,lib,dense=False):
    import proxsuite as prox
    _,l,u,*_ = samples[0]
    eq = l==u
    h,ae,ai = p.tocsc(),a[eq].tocsc(),a[~eq].tocsc()
    mode = prox.proxqp.sparse
    if dense:
        h,ae,ai = (np.asfortranarray(mat.toarray()) for mat in (h,ae,ai))
        mode = prox.proxqp.dense
    solver = mode.QP(p.shape[0],ae.shape[0],ai.shape[0])
    st = solver.settings
    st.compute_timings = True
    st.eps_abs = st.eps_rel = tol
    st.verbose = False
    for k,(q,l,u,_,_) in enumerate(samples):
        b,lo,hi = l[eq],l[~eq],u[~eq]
        tick = time.perf_counter()
        if k == 0:
            solver.init(h,q,ae,b,ai,lo,hi)
        else:
            st.initial_guess = prox.proxqp.InitialGuess.WARM_START_WITH_PREVIOUS_RESULT
            solver.update(g=q,b=b,l=lo,u=hi)
        solver.solve()
        wall = time.perf_counter()-tick
        result = solver.results
        info = result.info
        y = np.empty(len(l))
        y[eq],y[~eq] = result.y,result.z
        status = "solved" if info.status == prox.proxqp.QPSolverOutput.PROXQP_SOLVED else str(info.status)
        # ProxQP timers are in microseconds. Native setup_time includes
        # vector updates on subsequent calls, not constructor allocation.
        setup = info.setup_time * 1e-6
        yield status,result.x,y,0 if k else setup,info.solve_time*1e-6+(setup if k else 0),wall,[info.iter]


def run_case(name,n,seed,args,lib):
    p,a,samples = generate(name,n,seed,1+args.updates)
    for sample in samples:
        assert max(check(p,a,sample,*sample[3:])) < 1e-10
    runners = dict(xqp=run_xqp,osqp=run_osqp,piqp=run_piqp)
    if name in ("dense","equalities"):
        runners["piqp_dense"] = lambda *x: run_piqp(*x,dense=True)
    if args.sweep:
        from functools import partial
        runners = {"xqp":run_xqp}
        runners.update({f"osqp_{i}":partial(run_osqp,interval=i) for i in (1,5,10,25)})
    rows = defaultdict(list)
    # Discard a full warmup sequence for all solvers; each measured repeat
    # still constructs a fresh native instance. Rotate order across repeats.
    for r in range(-1,args.repeats):
        keys = list(runners)
        j = r % len(keys)
        for tag in keys[j:]+keys[:j]:
            for k,rec in enumerate(runners[tag](p,a,samples,args.tol,lib)):
                status,x,y,setup,solve,wall,stats = rec
                residuals = check(p,a,samples[k],x,y)
                valid = status=="solved" and max(residuals) <= args.gate
                if r >= 0:
                    rows[(tag,"warm" if k else "cold")].append({
                        "repeat": r,"step": k,"status": status,"valid": bool(valid),
                        "setup_us": setup*1e6,"solve_update_us": solve*1e6,
                        "native_us": (setup+solve)*1e6, "binding_us": wall*1e6,
                        "residuals": residuals,"work": stats})
    for (tag,phase), data in rows.items():
        record = dict(case=name,n=n,m=a.shape[0],seed=seed,solver=tag,phase=phase,
                      passed=sum(d["valid"] for d in data),total=len(data),
                      worst=np.max([d["residuals"] for d in data],axis=0).tolist())
        for field in ("setup_us","solve_update_us","native_us","binding_us"):
            record[field] = median(d[field] for d in data)
        if args.raw:
            record["samples"] = data
        yield record


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--lib",required=True)
    ap.add_argument("--repeats",type=int,default=5)
    ap.add_argument("--updates",type=int,default=5)
    ap.add_argument("--seeds",type=int,nargs="+",default=[347])
    ap.add_argument("--cases",nargs="+",choices=SIZES,default=list(SIZES))
    ap.add_argument("--tol",type=float,default=1e-7)
    ap.add_argument("--gate",type=float,default=1e-6)
    ap.add_argument("--raw",action="store_true")
    ap.add_argument("--small",action="store_true")
    ap.add_argument("--sweep",action="store_true",help="OSQP termination intervals instead of PIQP")
    args = ap.parse_args()
    assert args.repeats > 0 and args.updates > 0
    versions = {m.__name__:m.__version__ for m in (np,scipy,osqp,piqp)}
    meta = dict(versions=versions,platform=platform.machine(),python=sys.version.split()[0],
                settings={k:v for k,v in vars(args).items() if k!="lib"},
                affinity=sorted(os.sched_getaffinity(0)) if hasattr(os,"sched_getaffinity") else None)
    print(json.dumps(meta),flush=True)
    lib = bridge(args.lib)
    for name in args.cases:
        for n in SIZES[name][:1 if args.small else None]:
            for seed in args.seeds:
                for row in run_case(name,n,seed,args,lib):
                    print(json.dumps(row,allow_nan=False),flush=True)


if __name__ == "__main__":
    main()
