"""Strict-start regression and heterogeneous difference graph controls."""
from fractions import Fraction as F
from hashlib import sha256
import json
from pathlib import Path
import sys
import numpy as np

PREV=Path(__file__).resolve().parents[1]/'quotient'
sys.path.insert(0,str(PREV))
import cases
import starts
from audit import Audit,vec,rows,mv

FRESH=('long','branch','linked_tree','mixed','boundary')


def archived():
    doc=json.loads((PREV/'result.json').read_text())
    h=sha256()
    for _,n,case in cases.samples(int(doc['seed'],0)):
        for a in case:
            h.update(a.astype('<f8',copy=False).tobytes())
        yield 'original',n,case
    assert h.hexdigest()==doc['inputs']
    doc=json.loads((PREV/'starts.json').read_text())
    rng=np.random.default_rng(int(doc['seed'],0))
    h=sha256()
    for name in starts.TOPOLOGY:
        for record in doc['records'][name]:
            n=record['n']
            case=starts.sample(rng,n,name)
            for a in case:
                h.update(a.astype('<f8',copy=False).tobytes())
            yield name,n,case
    assert h.hexdigest()==doc['inputs']


def generate(rng,n,name,j):
    if name=='mixed' and j%2==0:
        return cases.sample(rng,'ordinary',n)
    # Normalized observations on permuted coordinates. A single narrow
    # root box, with the other box midpoints displaced away from the root.
    scales=2.**rng.integers(-4,7,n)
    z=rng.integers(-8,9,n)/8.
    vertices=rng.permutation(n).tolist()
    root=vertices[0]
    lo,hi=z-.05,z+.65
    lo[root],hi[root]=z[root]-.025,z[root]+.025
    a=list(np.eye(n))
    l,u=list(lo/scales),list(hi/scales)

    def edge(i,k,low,high):
        gain=2.**int(rng.integers(-5,6))
        r=np.zeros(n)
        r[i]=scales[i]*gain
        r[k]=-scales[k]*gain
        a.append(r)
        l.append(gain*(z[i]-z[k]+low))
        u.append(gain*(z[i]-z[k]+high))

    if name=='linked_tree':
        active=[]
        for i,k,b,f in np.array(vertices).reshape(-1,4):
            for left,right in ((i,k),(k,b),(b,i),(k,i)):
                edge(left,right,0.,0.)
            active.extend((i,f))
        vertices=active
    edges=[]
    for pos in range(1,len(vertices)):
        parent=pos-1
        if name in ('branch','linked_tree') and pos>=len(vertices)//2:
            parent=rng.integers(0,pos)
        edges.append((vertices[parent],vertices[pos]))
    rng.shuffle(edges)
    for i,k in edges:
        width=rng.uniform(.012,.018)
        edge(i,k,-width,width)
    i,k=edges[0]
    if name=='boundary':
        # Both directions force a hidden equality: feasible but not strict.
        edge(i,k,-.125,0.)
        edge(k,i,-.125,0.)
    else:
        edge(k,i,-.25,.25)
    if name=='mixed':
        # A valid three-term row makes the narrow graph route inapplicable.
        r=np.zeros(n)
        r[vertices[:3]]=scales[vertices[:3]]
        h=sum(z[vertices[:3]])
        a.append(r); l.append(h-2.); u.append(h+2.)
    w=rng.uniform(-1.,1.,(n,3))
    p=np.diag(rng.uniform(1.4,2.4,n))+(.15/n)*(w@w.T)
    p=np.triu(p)+np.triu(p,1).T
    q=-scales*(p@(z+rng.normal(0.,.35,n)))
    p=p*scales[:,None]*scales[None,:]
    a,l,u=np.array(a),np.array(l),np.array(u)
    # Only generation sees this profile; it is never a solver argument.
    az=mv(rows(a),vec(z/scales))
    assert all(b<=v<=c for b,v,c in zip(vec(l),az,vec(u)))
    if name!='boundary':
        assert all(b==c or b<v<c for b,v,c in zip(vec(l),az,vec(u)))
    midpoint=[(F(float(v))+F(float(w)))/2 for v,w in zip(l[:n],u[:n])]
    assert any(v<i or v>k for i,v,k in zip(vec(l),mv(rows(a),midpoint),vec(u)))
    return p,q,a,l,u


def fresh(seed):
    rng=np.random.default_rng(seed)
    for name in FRESH:
        for n in (32,64):
            previous=None
            for j in range(6):
                case=generate(rng,n,name,j)
                pattern=case[2]!=0
                assert previous is None or not np.array_equal(pattern,previous)
                previous=pattern
                yield name,n,case
