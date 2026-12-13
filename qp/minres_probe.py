"""One untimed operation-count pass. No profiling clock or external solvers."""
import argparse
import csv
import ctypes as ct
import os
from pathlib import Path
import numpy as np
from scipy import sparse as sp
from affine_cases import D,multiply,fingerprint
from minres_cases import GROUPS,generate

TAGS=("solved","primal_infeasible","dual_infeasible","limit","numerical","profile_limit")
TOTALS=("index case n metric status certified arithmetic extra_structure charged steps "
        "sweeps newton factors visits accepted rolled_back ray_checked primal dual normal "
        "comp width lower upper alpha model_sha256 point_sha256").split()
VISITS=("index case n metric correction retry working_rows ceiling outer_terms lower_slots "
        "peak_tail sum_tail2 steps arithmetic extra_structure build_arithmetic tri_arithmetic "
        "condition_estimate true_before true_after route outcome").split()


class Csr(ct.Structure):
    _fields_=[("n",ct.c_int),("off",ct.c_void_p),("idx",ct.c_void_p),("val",ct.c_void_p)]

    @staticmethod
    def wrap(m):
        assert m.indptr.dtype==m.indices.dtype==np.int32
        assert m.has_sorted_indices and m.data.dtype==np.float64
        return Csr(m.shape[0],m.indptr.ctypes.data,m.indices.ctypes.data,m.data.ctypes.data)


def check_ray(audit,code,v):
    if not np.isfinite(v).all():
        return False
    pairs=[float(t).as_integer_ratio() for t in v]
    d=max((b for _,b in pairs),default=1)
    v=[a*(d//b) for a,b in pairs]
    if code==1:
        if len(v)!=len(audit.a):
            return False
        aty=[0]*len(audit.p)
        for i,row in enumerate(audit.a):
            for j,c in row:
                aty[j]+=c*v[i]
        cost=sum(t*(audit.hi[i] if t>0 else audit.lo[i]) for i,t in enumerate(v))
        return not any(aty) and cost<0
    if code==2:
        # All generated rows have both finite bounds.
        return (len(v)==len(audit.p) and not any(multiply(audit.p,v))
                and not any(multiply(audit.a,v))
                and sum(t*q for t,q in zip(v,audit.q,strict=True))<0)
    return False


def collect(lib,idx,mode,model,audit,totals,visits):
    p,a,q,l,u=model
    p=sp.tril(p,format="csr")
    p.sort_indices()
    n,m=len(q),len(l)
    x,y,cert=np.empty(n),np.empty(m),np.empty(max(n,m))
    stats=np.zeros(8,dtype=np.uint64)
    code=lib.run(Csr.wrap(p),Csr.wrap(a),q.ctypes.data,l.ctypes.data,u.ctypes.data,mode,
                 x.ctypes.data,y.ctypes.data,cert.ctypes.data,stats.ctypes.data)
    if code<0:
        raise RuntimeError(f"case {idx} mode {mode} native code {code} (-2 = baseline mismatch)")
    arithmetic,indexing,steps,sweeps,newton,factors,calls,length=stats.tolist()
    checked=""
    if code in (1,2):
        checked=int(check_ray(audit,code,cert[:length]))
    ok,errors=audit.check(x,y)
    ok=ok and code==0
    key=[idx,*GROUPS[idx],"augmented" if mode else "base"]
    used=rolled=seen=0
    limits={}
    for j in range(calls):
        integers=np.zeros(13,dtype=np.uint64)
        values=np.zeros(3,dtype=np.float64)
        info=(ct.c_char_p*2)()
        assert lib.visit(j,integers.ctypes.data,values.ctypes.data,info)==0
        path,exit_status=(t.decode() for t in info)
        detail=integers.tolist()
        call,retry,rows,limit,terms,slots,peak,square,k=detail[:9]
        if retry==0:
            limits[call]=[k,limit]
        else:
            assert call in limits and retry==1
            limits[call][0]+=k
        if path=="transformed":
            assert terms<=24*n and slots<=16*n and peak<=64 and square<=256*n
            assert 0<values[0]<=2**24
            used+=1
            rolled+=int(exit_status!="proposal" and exit_status!="zero")
        seen+=k
        visits.writerow([*key,*detail,*(format(v,".10g") for v in values),path,exit_status])
    assert seen==steps and all(k<=limit for k,limit in limits.values())
    totals.writerow([*key,TAGS[code],int(ok),arithmetic,indexing,arithmetic+indexing,steps,
                     sweeps,newton,factors,calls,used,rolled,checked,*errors,
                     audit.sha,fingerprint(x,y)])
    return dict(ok=ok,steps=steps,work=arithmetic+indexing,used=used,wrong=code in (1,2)
                or (code==0 and not ok))


def main():
    ap=argparse.ArgumentParser()
    ap.add_argument("--lib",required=True)
    ap.add_argument("--out",type=Path,required=True)
    args=ap.parse_args()
    if not __debug__ or len(os.sched_getaffinity(0))!=1:
        raise RuntimeError("run with assertions and CPU affinity")
    lib=ct.CDLL(args.lib)
    p=ct.c_void_p
    lib.run.argtypes=[Csr,Csr,p,p,p,ct.c_int,p,p,p,p]
    lib.run.restype=ct.c_int
    lib.visit.argtypes=[ct.c_size_t,p,p,p]
    lib.visit.restype=ct.c_int
    args.out.mkdir(exist_ok=True)
    with (args.out/"minres-work.csv").open("x") as f,(args.out/"minres-visits.csv").open("x") as g:
        totals=csv.writer(f,lineterminator="\n")
        visits=csv.writer(g,lineterminator="\n")
        totals.writerow(TOTALS)
        visits.writerow(VISITS)
        gates=[]
        for idx,(case,n) in enumerate(GROUPS):
            model,audit=generate(idx)
            b,t=(collect(lib,idx,mode,model,audit,totals,visits) for mode in (0,1))
            gate=not b["wrong"] and not t["wrong"] and (not b["ok"] or t["ok"])
            if idx<4:
                gate=gate and b["ok"] and t["ok"] and b["steps"]>0 and t["used"]>0 and (
                    b["steps"]>=4*t["steps"] and b["work"]>=2*t["work"])
            gates.append(bool(gate))
            print(idx,case,n,"steps",b["steps"],t["steps"],"work",b["work"],t["work"],
                  "certified",b["ok"],t["ok"],"gate",bool(gate),flush=True)
            f.flush()
            g.flush()
    print("REVIEW_ONLY" if all(gates) else "STOP")


if __name__=="__main__":
    main()
