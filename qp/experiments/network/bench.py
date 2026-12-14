"""One bounded native replay; independent exact audit outside native clocks."""
import argparse
from importlib.metadata import version
import json
import os
from pathlib import Path
import platform
import resource
import signal
import time
import score
from audit import Audit,METRICS
from cases import CASES,FRAMES,groups,digest,inputs
from driver import METHODS,load,packet,audited,smoke


def guard():
    (cpu,)=os.sched_getaffinity(0)

    def sample():
        lines=Path('/proc/stat').read_text().splitlines()
        out={}
        for name in ('cpu',f'cpu{cpu}'):
            row=next(z for z in lines if z.startswith(name+' '))
            ticks=list(map(int,row.split()[1:9]))
            out[name]=ticks[3],sum(ticks)
        return out

    start=sample()
    time.sleep(1.)
    end=sample()
    idle={k:(end[k][0]-v[0])/max(1,end[k][1]-v[1]) for k,v in start.items()}
    if min(idle.values())<.9:
        raise RuntimeError(('busy, no timing',idle))
    return idle


def run(lib,seed,output):
    if not 0<resource.getrlimit(resource.RLIMIT_AS)[0]<=4*1024**3:
        raise RuntimeError('apply 4 GiB limit')
    signal.alarm(480)
    seqs=groups(seed)
    data={c:inputs(seq) for c,seq in seqs.items()}
    audits={c:[Audit(f) for f in seq] for c,seq in seqs.items()}
    for case in seqs:
        for method in METHODS:
            packet(lib,data[case],method)
    idle=guard()
    output.mkdir()
    packets=[]
    for rep in range(score.REPEATS):
        for k,case in enumerate(seqs):
            shift=(rep*5+k*7)%len(METHODS)
            for method in METHODS[shift:]+METHODS[:shift]:
                packets.append((case,method,rep,packet(lib,data[case],method,True)))
    rows=[dict(r,case=c,method=m,repeat=rep) for c,m,rep,result in packets
          for r in audited(audits[c],result)]
    with (output/'calls.jsonl').open('x') as f:
        for r in rows:
            print(json.dumps(r,allow_nan=False),file=f)
    cells=score.summarize(rows)
    cpu=next(z.split(':')[1].strip() for z in Path('/proc/cpuinfo').read_text().splitlines()
             if z.startswith('model name'))
    summary=dict(seed=hex(seed),cpu=cpu,idle=idle,python=platform.python_version(),
                 inputs={c:dict(sha256=digest(v),n=data[c][1],m=data[c][2])
                         for c,v in seqs.items()},ranking=score.rank(cells),cells=cells)
    (output/'result.json').write_text(json.dumps(summary,indent=2,allow_nan=False)+'\n')
    print(json.dumps(summary['ranking'],indent=2))


if __name__=='__main__':
    if not __debug__:
        raise RuntimeError('assertions required')
    if any(os.environ.get(k)!='1' for k in ('OPENBLAS_NUM_THREADS','OMP_NUM_THREADS',
                                           'MKL_NUM_THREADS')):
        raise RuntimeError('set single-thread environment')
    assert (METHODS,CASES,METRICS,FRAMES)==(score.METHODS,score.CASES,score.METRICS,score.FRAMES)
    pins=json.loads((Path(__file__).resolve().parents[2]/'lateral/native/native.json')
                    .read_text())['versions']
    assert {k:version(k) for k in pins}==pins
    parser=argparse.ArgumentParser()
    parser.add_argument('lib',type=Path)
    parser.add_argument('--smoke',action='store_true')
    parser.add_argument('--seed',type=lambda s:int(s,0))
    parser.add_argument('--output',type=Path)
    args=parser.parse_args()
    lib=load(args.lib)
    if args.smoke:
        smoke(lib)
    elif args.seed is not None and args.output:
        run(lib,args.seed,args.output)
    else:
        parser.error('provide --smoke or both --seed and --output')
