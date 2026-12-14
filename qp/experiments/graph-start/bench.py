"""Cold solver plus graph retry. Account for all work, not latency."""
import argparse
import ctypes as ct
from hashlib import sha256
import itertools
import json
from pathlib import Path
import numpy as np

import samples
from audit import Audit
from driver import CODES

ROUTES=('unchanged','unsupported','capacity','no_grid','witness','retry',
        'shifted','dual','recovered')


def load(path):
    lib=ct.CDLL(str(path.resolve()))
    lib.graph_call.argtypes=[ct.c_int]*2+[ct.c_void_p]*8
    lib.graph_call.restype=ct.c_int
    return lib


def run(lib,case):
    p,q,a,l,u=case
    m,n=a.shape
    assert p.shape==(n,n) and q.shape==(n,) and l.shape==u.shape==(m,)
    assert all(v.dtype==np.float64 and v.flags.c_contiguous and np.isfinite(v).all()
               for v in case)
    xy=np.full(n+m,np.nan)
    proof=np.full(2+2*n,np.nan)
    codes=np.full(13,-1,np.int32)
    rc=lib.graph_call(n,m,*(v.ctypes.data for v in (*case,xy,proof,codes)))
    if rc:
        raise RuntimeError(rc)
    ok,base,retry,route,bp,rp,trials,sweeps,arcs,bs,rs,reserve,cert=map(int,codes)
    verifier=Audit(case,proof[:-1],ok or cert)
    gate,metrics=verifier.check(xy) if ok else ('not_returned',{})
    assert arcs==2*m*sweeps
    assert not cert or ROUTES[route] in ('witness','retry','shifted','dual','recovered')
    return dict(n=n,m=m,base=CODES[base],route=ROUTES[route],
                retry=CODES[retry] if rp else 'none',returned=ok,gate=gate,metrics=metrics,
                initial_sweeps=bp,retry_sweeps=rp,initial_stock=bs,retry_stock=rs,
                graph_trials=trials,relax_sweeps=sweeps,arc_tests=arcs,
                reserve_shift=reserve,graph_witness=cert,max_extra=float(proof[-1]))


if __name__=='__main__':
    import graph_score as score
    if not __debug__:
        raise RuntimeError('assertions required')
    cli=argparse.ArgumentParser()
    cli.add_argument('lib',type=Path)
    cli.add_argument('--seed',required=True,type=lambda s:int(s,0))
    cli.add_argument('--output',required=True,type=Path)
    args=cli.parse_args()
    lib=load(args.lib)
    h=sha256()
    entries=[]
    for name,n,case in itertools.chain(samples.archived(),samples.fresh(args.seed)):
        for a in case:
            h.update(a.astype('<f8',copy=False).tobytes())
        entries.append(dict(name=name,**run(lib,case)))
    summary=score.summarize(entries)
    result=dict(seed=hex(args.seed),numpy=np.__version__,inputs=h.hexdigest(),
                cells=summary,failures=score.verdict(summary))
    args.output.mkdir()
    with (args.output/'calls.jsonl').open('x') as f:
        for r in entries:
            print(json.dumps(r,allow_nan=False),file=f)
    (args.output/'result.json').write_text(json.dumps(result,indent=2,allow_nan=False)+'\n')
    print(result['failures'])
