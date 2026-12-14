"""Fresh asymmetric cold-start stress, using the frozen solver and auditor."""
import argparse
from collections import Counter
from fractions import Fraction as F
from hashlib import sha256
import json
from pathlib import Path
import numpy as np
from audit import Audit,vec,rows,mv
from driver import load,run

TOPOLOGY=('pairs','chain')


def sample(rng,n,topology):
    s=2.**rng.integers(0,9,n)
    z=rng.integers(-8,9,n)/8.
    order=rng.permutation(n)
    if topology=='pairs':
        anchors=order[::2]
        edges=list(zip(order[::2],order[1::2]))
    else:
        anchors=order[:1]
        edges=list(zip(order,order[1:]))
    rng.shuffle(edges)
    lo,hi=z-.05,z+.65
    lo[anchors]=z[anchors]-.025
    hi[anchors]=z[anchors]+.025
    a=list(np.eye(n))
    l,u=list(lo/s),list(hi/s)
    for i,j in edges:
        row=np.zeros(n)
        row[i],row[j]=s[i],-s[j]
        a.append(row)
        l.append(z[i]-z[j]-.015)
        u.append(z[i]-z[j]+.015)
    t=rng.uniform(-1.,1.,(n,3))
    k=np.diag(rng.uniform(1.4,2.4,n))+(.15/n)*(t@t.T)
    k=np.triu(k)+np.triu(k,1).T
    p=k*s[:,None]*s[None,:]
    q=-s*(k@(z+rng.normal(0.,.35,n)))
    a,l,u=np.array(a),np.array(l),np.array(u)
    feasible=vec(z/s)
    midpoint=[(F(float(v))+F(float(w)))/2 for v,w in zip(l[:n],u[:n])]
    assert all(i<v<j for i,v,j in zip(vec(l),mv(rows(a),feasible),vec(u)))
    assert any(v<i or v>j for i,v,j in zip(vec(l),mv(rows(a),midpoint),vec(u)))
    return p,q,a,l,u


def replay(lib,seed):
    rng=np.random.default_rng(seed)
    digest=sha256()
    data={}
    for topology in TOPOLOGY:
        group=[]
        for n in (12,24):
            for _ in range(8):
                f=sample(rng,n,topology)
                for a in f:
                    digest.update(a.astype('<f8',copy=False).tobytes())
                status,xy,proof,ready,steps,fallback=run(lib,f)
                verifier=Audit(f,proof,ready)
                gates=[verifier.check(v)[0] if s=='ok' else 'not_returned'
                       for s,v in zip(status,xy)]
                group.append(dict(n=n,ready=ready,sweeps=steps,fallback=fallback,
                                  status=status,gates=gates))
        data[topology]=group
    return dict(seed=hex(seed),inputs=digest.hexdigest(),records=data)


def summarize(data):
    out={}
    assert set(data)==set(TOPOLOGY)
    for name,items in data.items():
        assert Counter(r['n'] for r in items)=={12:8,24:8}
        assert all(1<=r['sweeps']<=128 for r in items)
        good=[sum(r['gates'][i]=='ok' for r in items) for i in range(3)]
        returns=sum(r['status'][0]=='ok' for r in items)
        out[name]=dict(verified=good,proposals=returns,
                       ready=sum(r['ready'] for r in items),
                       passes=dict(Counter(str(r['sweeps']) for r in items)),
                       fallback=sum(r['fallback'] for r in items),
                       passed=returns==good[0] and returns>=15)
    return out


if __name__=='__main__':
    if not __debug__:
        raise RuntimeError('assertions required')
    p=argparse.ArgumentParser()
    p.add_argument('--check',type=Path)
    p.add_argument('--lib',type=Path)
    p.add_argument('--seed',type=lambda s:int(s,0))
    p.add_argument('--output',type=Path)
    a=p.parse_args()
    if a.check:
        d=json.loads(a.check.read_text())
        assert summarize(d['records'])==d['summary']
    else:
        d=replay(load(a.lib),a.seed)
        d['summary']=summarize(d['records'])
        with a.output.open('x') as f:
            print(json.dumps(d,indent=2),file=f)
    print(d['summary'])
