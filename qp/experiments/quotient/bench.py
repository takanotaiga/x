"""Cold, correctness-only replay. No timing or supplied center."""
import argparse
from hashlib import sha256
import json
from pathlib import Path
import platform
import numpy as np

import audit
import cases
import driver
import score


def run(lib,seed,out):
    out.mkdir()
    h=sha256()
    rows=[]
    for k,(family,n,case) in enumerate(cases.samples(seed)):
        for a in case:
            h.update(a.astype('<f8',copy=False).tobytes())
        status,xy,proof,ready,steps,fallback=driver.run(lib,case)
        verifier=audit.Audit(case,proof,ready)
        record=dict(family=family,size=n,index=k%cases.COUNT,
                    sweeps=steps,ready=ready,fallback=fallback)
        for method,s,v in zip(score.METHODS,status,xy,strict=True):
            if s=='ok':
                gate,metrics=verifier.check(v)
            else:
                gate,metrics='not_returned',{}
            record[method]=dict(status=s,gate=gate,metrics=metrics)
        if status[0]=='original':
            record['lift_gate']=verifier.check(xy[0])[0]
        rows.append(record)
    cells=score.summarize(rows)
    info=dict(seed=hex(seed),python=platform.python_version(),numpy=np.__version__,
              inputs=h.hexdigest(),cells=cells,failures=score.verdict(cells))
    with (out/'calls.jsonl').open('x') as f:
        for row in rows:
            print(json.dumps(row,allow_nan=False),file=f)
    (out/'result.json').write_text(json.dumps(info,indent=2,allow_nan=False)+'\n')


if __name__=='__main__':
    if not __debug__:
        raise RuntimeError('assertions required')
    assert (score.FAMILIES,score.SIZES,score.COUNT,score.METRICS)==(
        cases.FAMILIES,cases.SIZES,cases.COUNT,audit.METRICS)
    p=argparse.ArgumentParser()
    p.add_argument('lib',type=Path)
    p.add_argument('--seed',required=True,type=lambda v:int(v,0))
    p.add_argument('--output',required=True,type=Path)
    a=p.parse_args()
    run(driver.load(a.lib),a.seed,a.output)
