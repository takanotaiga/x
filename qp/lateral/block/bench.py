"""Single frozen dense replay. Old controls, guard and audit are unchanged."""
import argparse
import ctypes as ct
import json
import os
from pathlib import Path
import platform
import resource
import signal
import numpy as np

import rank
import replay as old
from lateral_cases import N, A, digest
from lateral_audit import Audit, selftest


def disjoint_pins(rng, edges, count):
    connected=np.zeros(N,dtype=bool)
    connected[edges]=True
    components=np.split(np.arange(N),np.flatnonzero(~connected)[1:])
    chosen=rng.choice(len(components),count,replace=False)
    return np.array([rng.choice(components[j]) for j in chosen])


def generate(case,rng):
    order=rng.permutation(N)
    signs=rng.choice([-1.,1.],N)
    edges=np.empty(0,dtype=int)
    for j in range(rank.old.FRAMES):
        if case=='moving18':
            pins=np.roll(order,2*j)[:18]
        elif case=='density':
            size=3+int(round(36*(1-abs(2*j/(rank.old.FRAMES-1)-1))))
            pins=order[:size]
        elif case=='ladder' and j%4==0:
            starts=np.arange(0,48,8)+rng.integers(0,4,6)
            edges=(starts[:,None]+np.arange(1,5)).flatten()
            pins=starts+rng.integers(0,5,6)
            signs=(-1.)**np.arange(N)
        elif case=='churn' or (case=='mixed' and j%4==0):
            edges=rng.choice(np.arange(1,N),rng.integers(10,24),replace=False)
            pins=disjoint_pins(rng,edges,rng.integers(6,13))
            signs=rng.choice([-1.,1.],N)
            for k in sorted(edges):
                signs[k]=-signs[k-1]
        r=rng.normal(size=(N,N))
        p=r.T@r/N+np.diag(rng.uniform(2.,4.,N))
        p=np.asfortranarray(np.triu(p)+np.triu(p,1).T)
        x=signs*rng.uniform(.06,.16,N)
        x[pins]=signs[pins]*.25
        u=np.r_[np.full(N,.25),np.full(N,.75)]
        u[N+edges]=np.abs(x[edges]-x[edges-1])
        y=np.zeros(2*N)
        y[pins]=signs[pins]*rng.uniform(.2,.8,len(pins))
        y[N+edges]=signs[edges]*rng.uniform(.2,.8,len(edges))
        # Planted supports are for generation only. The actual rounded
        # binary64 QP and returned point are independently audited.
        q=-(p@x+A.T@y)
        yield p,q,A,-u,u


def groups(seed):
    previous=json.loads((old.HERE/'result.json').read_text())
    seqs=old.groups(int(previous['seed'],0))
    assert {c:digest(v) for c,v in seqs.items()}==previous['inputs']
    rng=np.random.default_rng(seed)
    for c in rank.CASES[len(seqs):]:
        seqs[c]=list(generate(c,rng))
        for a,b in zip(seqs[c],seqs[c][1:]):
            d=a[0]-b[0]
            assert np.count_nonzero(d)==N*N and np.linalg.matrix_rank(d)==N
    assert tuple(seqs)==rank.CASES
    return seqs


def load(path):
    lib=ct.PyDLL(str(path.resolve()))
    lib.reverse_packet.argtypes=[ct.c_int]*2+[ct.c_void_p]*3+[ct.c_int]
    lib.block_packet.argtypes=[ct.c_int]+[ct.c_void_p]*3+[ct.c_int]
    lib.reverse_packet.restype=lib.block_packet.restype=ct.c_int
    return lib


def packet(lib,data,method,timed=False):
    if method!='block':
        return old.packet(lib,data,method,timed)
    xy=np.full((len(data),3*N),np.nan)
    stats=np.full((len(data),6),-1,dtype=np.int64)
    assert data.dtype==np.float64 and data.flags.c_contiguous and data.shape[1]==7750
    ret=lib.block_packet(len(data),data.ctypes.data,xy.ctypes.data,stats.ctypes.data,int(timed))
    if ret:
        raise RuntimeError((method,ret))
    return xy,stats


def audited(audits,packet):
    xy,stats=packet
    for i,r in enumerate(old.audited(audits,(xy,stats[:,:4]))):
        proj,miss=map(int,stats[i,4:]) if stats.shape[1]==6 else (0,0)
        yield dict(r,projections=proj,miss=miss)


def smoke(lib):
    old.smoke(lib)
    seq=[]
    for j in (0,18,18,50,0,0):
        p=np.eye(N)*2.
        q=np.zeros(N)
        q[:j]=-1.
        u=np.r_[np.full(N,.25),np.full(N,.75)]
        seq.append((p,q,A,-u,u))
    data=old.inputs(seq)
    rows=list(audited([Audit(f) for f in seq],packet(lib,data,'block')))
    assert all(r['status']==0 and r['gate']=='ok' and not r['fallback'] for r in rows)
    assert [r['miss'] for r in rows]==[0,1,0,0,0,0]
    assert [r['projections'] for r in rows]==[0,2,1,2,2,0]
    # Valid QP where the proposal still exhausts its budget. Require the
    # charged fallback to return a checked stock point, not a stale guess.
    u=np.r_[np.full(N,.25),.75,np.full(N-1,.005)]
    hard=(np.eye(N),np.sin(.1*np.arange(N)),A,-u,u)
    r,=audited([Audit(hard)],packet(lib,old.inputs([hard]),'block'))
    assert r['projections']==16 and r['fallback']==1 and r['status']==0 and r['gate']=='ok'
    print('Hybrid: sparse -> block -> sparse and forced stock fallback passed')


def run(lib,seed,output):
    if not 0<resource.getrlimit(resource.RLIMIT_AS)[0]<=4*1024**3:
        raise RuntimeError('apply 4 GiB limit')
    signal.alarm(480)
    seqs=groups(seed)
    data={c:old.inputs(seq) for c,seq in seqs.items()}
    audits={c:[Audit(f) for f in seq] for c,seq in seqs.items()}
    methods=rank.METHODS
    for case in seqs:
        for method in methods:
            packet(lib,data[case],method)
    idle=old.guard()
    output.mkdir()
    packets=[]
    for rep in range(rank.REPEATS):
        for k,case in enumerate(seqs):
            shift=(rep*5+k*7)%len(methods)
            for method in methods[shift:]+methods[:shift]:
                packets.append((case,method,rep,packet(lib,data[case],method,True)))
    rows=[dict(r,case=c,method=m,repeat=rep) for c,m,rep,result in packets
          for r in audited(audits[c],result)]
    with (output/'calls.jsonl').open('x') as f:
        for r in rows:
            print(json.dumps(r,allow_nan=False),file=f)
    cells=rank.summarize(rows)
    cpu=next(z.split(':')[1].strip() for z in Path('/proc/cpuinfo').read_text().splitlines()
             if z.startswith('model name'))
    summary=dict(seed=hex(seed),cpu=cpu,idle=idle,python=platform.python_version(),
                 inputs={c:digest(v) for c,v in seqs.items()},
                 ranking=rank.rank(cells),cells=cells)
    (output/'result.json').write_text(json.dumps(summary,indent=2,allow_nan=False)+'\n')
    print(json.dumps(summary['ranking'],indent=2))


if __name__=='__main__':
    if not __debug__:
        raise RuntimeError('assertions required')
    if any(os.environ.get(k)!='1' for k in ('OPENBLAS_NUM_THREADS','OMP_NUM_THREADS',
                                           'MKL_NUM_THREADS')):
        raise RuntimeError('set single-thread environment')
    parser=argparse.ArgumentParser()
    parser.add_argument('lib',type=Path)
    parser.add_argument('--smoke',action='store_true')
    parser.add_argument('--seed',type=lambda s:int(s,0))
    parser.add_argument('--output',type=Path)
    args=parser.parse_args()
    lib=load(args.lib)
    selftest()
    if args.smoke:
        smoke(lib)
    elif args.seed is not None and args.output:
        run(lib,args.seed,args.output)
    else:
        parser.error('provide --smoke or both --seed and --output')
