"""Reproduce one dense reuse experiment; timed region lives in packet.cpp."""
import argparse
import ctypes as ct
from importlib.metadata import version
import json
import os
from pathlib import Path
import platform
import resource
import signal
import sys
import time

import numpy as np
import score
HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
from lateral_cases import build, trajectory, digest, N, A
from lateral_audit import Audit, selftest, METRICS


def bend(rng):
    phases = rng.uniform(-np.pi, np.pi, 4)
    v0 = rng.uniform(7., 13.)
    for j in range(score.FRAMES):
        t = .03*j
        s = t+.1*np.arange(N)
        v = v0+2.1*np.cos(s+phases[0])+.5*np.sin(3*s)
        k = .041*np.sin(2*s+phases[1])+.008*np.sin(6*s+phases[2])

        def steer(w):
            return .11*np.sin(2*w+phases[1])+.022*np.sin(6*w+phases[2])

        state = np.array([.51*np.cos(t*4+phases[3]), .065*np.sin(2*t), steer(t-.2)])
        yield build(v,k,k.copy(),state,steer(t),steer(t-.03))


def scattered(rng, count):
    # Synthetic bank with a changing full-rank Gram Hessian. Keep some
    # support but move one contact per frame, not necessarily near the anchor.
    ids = rng.permutation(N)
    signs = rng.choice([-1., 1.], size=N)
    for j in range(score.FRAMES):
        r = rng.normal(size=(N,N))
        p = (r.T @ r)/N + np.diag(rng.uniform(2.,4.,N))
        p = np.asfortranarray(np.triu(p)+np.triu(p,1).T)
        active = np.roll(ids,j)[:count]
        x = rng.uniform(-.15,.15,N)
        x[active] = signs[active]*.25
        q = -(p @ x)
        q[active] -= signs[active]*rng.uniform(.2,.8,count)
        u = np.r_[np.full(N,.25), np.full(N,.75)]
        yield p, q, A, -u, u


def groups(seed):
    pin = json.loads((HERE.parent/'native/native.json').read_text())
    assert {n:version(n) for n in pin['versions']} == pin['versions']
    seqs = {}
    for case in ('sweep','switch'):
        frames = [build(*trajectory(case,j)) for j in range(score.FRAMES)]
        assert digest(frames) == pin['inputs'][case]
        seqs[case] = frames
    rng = np.random.default_rng(seed)
    seqs['bend'] = list(bend(rng))
    seqs['scattered'] = list(scattered(rng,3))
    seqs['crowded'] = list(scattered(rng,18))
    assert tuple(seqs) == score.CASES
    for seq in seqs.values():
        assert len(seq)==score.FRAMES
        for a,b in zip(seq,seq[1:]):
            d = a[0]-b[0]
            assert np.count_nonzero(d)==N*N and np.linalg.matrix_rank(d)==N
    return seqs


def inputs(seq):
    assert all(np.array_equal(f[2],A) and all(np.isfinite(t).all() for t in f)
               for f in seq)
    return np.array([np.concatenate([v.ravel(order='F') for v in f]) for f in seq])


def packet(lib, data, method, timed):
    xy = np.full((len(data),3*N),np.nan)
    stats = np.full((len(data),4),-1,dtype=np.int64)
    assert data.dtype==np.float64 and data.flags.c_contiguous and data.shape[1]==7750
    ret = lib.reverse_packet(score.METHODS.index(method),len(data),data.ctypes.data,
                             xy.ctypes.data,stats.ctypes.data,int(timed))
    if ret:
        raise RuntimeError((method,ret))
    return xy,stats


def audited(audits, result):
    xy,stats = result
    for i,(v,parts) in enumerate(zip(xy,stats)):
        raw,ns,status,fallback = map(int,parts)
        gate,values = audits[i].check(v[:N],v[N:])
        r = dict(frame=i,raw=raw,ns=ns,status=status,fallback=fallback,gate=gate)
        if values is not None:
            r.update(zip(METRICS,values))
        yield r


def smoke(lib):
    # Simple unrelated equations, including a forced full stock fallback.
    seq = []
    for j,count in enumerate([0,2,18,0]):
        p = np.eye(N)*(1.+j)
        q = np.zeros(N)
        q[:count] = -3.
        u = np.r_[np.full(N,.25),np.full(N,.75)]
        seq.append((p,q,A,-u,u))
    data = inputs(seq)
    audits = [Audit(f) for f in seq]
    for method in score.METHODS:
        rows = list(audited(audits,packet(lib,data,method,False)))
        print(method,[(r['status'],r['gate'],r['fallback']) for r in rows])
        if method in ('xqp','reverse','hp_dense_s9'):
            assert all(r['status']==0 and r['gate']=='ok' for r in rows)
        if method=='reverse':
            assert [r['fallback'] for r in rows]==[0,0,1,0]


def guard():
    (cpu,) = os.sched_getaffinity(0)

    def sample():
        lines = Path('/proc/stat').read_text().splitlines()
        out = {}
        for name in ('cpu',f'cpu{cpu}'):
            row = next(z for z in lines if z.startswith(name+' '))
            ticks = list(map(int,row.split()[1:9]))
            out[name] = ticks[3],sum(ticks)
        return out

    start = sample()
    time.sleep(1.)
    end = sample()
    idle = {k:(end[k][0]-v[0])/max(1,end[k][1]-v[1]) for k,v in start.items()}
    if min(idle.values())<.9:
        raise RuntimeError(('busy, no timing',idle))
    return idle


def run(lib, seed, output):
    if not 0 < resource.getrlimit(resource.RLIMIT_AS)[0] <= 4*1024**3:
        raise RuntimeError('apply 4 GiB limit')
    signal.alarm(480)
    seqs = groups(seed)
    data = {c:inputs(seq) for c,seq in seqs.items()}
    audits = {c:[Audit(f) for f in seq] for c,seq in seqs.items()}
    methods = score.METHODS
    for case in seqs:
        for method in methods:
            packet(lib,data[case],method,False)
    idle = guard()
    output.mkdir()
    packets = []
    for rep in range(score.REPEATS):
        for k,case in enumerate(seqs):
            shift = (rep*5+k*7)%len(methods)
            for method in methods[shift:]+methods[:shift]:
                packets.append((case,method,rep,packet(lib,data[case],method,True)))
    rows = [dict(r,case=c,method=m,repeat=rep) for c,m,rep,result in packets
            for r in audited(audits[c],result)]
    with (output/'calls.jsonl').open('x') as f:
        for r in rows:
            print(json.dumps(r,allow_nan=False),file=f)
    cells = score.summarize(rows)
    cpu = next(z.split(':')[1].strip() for z in Path('/proc/cpuinfo').read_text().splitlines()
               if z.startswith('model name'))
    summary = dict(seed=hex(seed),cpu=cpu,idle=idle,python=platform.python_version(),
                   inputs={c:digest(v) for c,v in seqs.items()},
                   ranking=score.evaluate(cells),cells=cells)
    (output/'result.json').write_text(json.dumps(summary,indent=2,allow_nan=False)+'\n')
    print(json.dumps(summary['ranking'],indent=2))


if __name__ == '__main__':
    if not __debug__:
        raise RuntimeError('assertions required')
    if any(os.environ.get(k)!='1' for k in ('OPENBLAS_NUM_THREADS','OMP_NUM_THREADS',
                                           'MKL_NUM_THREADS')):
        raise RuntimeError('set single-thread environment')
    parser = argparse.ArgumentParser()
    parser.add_argument('lib',type=Path)
    parser.add_argument('--smoke',action='store_true')
    parser.add_argument('--seed',type=lambda s:int(s,0))
    parser.add_argument('--output',type=Path)
    args = parser.parse_args()
    lib = ct.PyDLL(str(args.lib.resolve()))
    lib.reverse_packet.argtypes = [ct.c_int]*2+[ct.c_void_p]*3+[ct.c_int]
    lib.reverse_packet.restype = ct.c_int
    assert score.METRICS == METRICS
    selftest()
    if args.smoke:
        smoke(lib)
    elif args.seed is not None and args.output:
        run(lib,args.seed,args.output)
    else:
        parser.error('provide --smoke or both --seed and --output')
