"""Fresh planted synthetic cases only; no solver supplies the oracle labels."""
import numpy as np
from scipy import sparse as sp

SEED = 715039
FAMILIES = ("dense25", "dense75", "dense_spd", "links16", "links3", "random", "ties")
TASKS = [(family, n) for family in FAMILIES for n in
         ((96, 192) if family.startswith("dense") else (256, 768))]
D = 65536


def generate(family, n):
    rng = np.random.default_rng([SEED, FAMILIES.index(family), n])
    m = 3*n//2
    if family.startswith("dense"):
        k = {"dense25": n//4, "dense75": 3*n//4, "dense_spd": n}[family]
        shift = 0 if k<n else 1/64
        # Non-orthogonal, non-diagonally-dominant constraints, no box rows.
        g = sp.csr_matrix(rng.integers(-40, 41, (k,n))/256)
        a = sp.csr_matrix(rng.integers(-32, 33, (m,n))/256)
        w = {"dense25": 7*n//8, "dense75": n//2, "dense_spd": n//3}[family]
    else:
        # Independently shuffle grid labels and all constraint rows.
        width = 16 if n==256 else 32
        perm = rng.permutation(n)
        grid = [(i,i+s) for i in range(n) for s in (1,width)
                if i+s<n and (s!=1 or (i+1)%width)]
        shift = {"links16": 1/8, "links3": 1/1024, "random": 1/16, "ties": 1/4096}[family]
        def build(triplets,count):
            ii,jj,v = zip(*triplets)
            return sp.csr_matrix((np.array(v,dtype=float),(ii,jj)),shape=(count,n))
        terms = []
        for row,(i,j) in enumerate(grid):
            if family=="random":
                i,j = rng.choice(n,2,replace=False)
            weight = rng.integers(32,161)/256
            terms.extend(((row,perm[i],weight), (row,perm[j],-weight)))
        g = build(terms,len(grid))
        terms=[]
        for row in range(m):
            divisor = 16 if family=="links16" else 3
            if family=="random" or row % divisor==0:
                cols = rng.choice(n, 5 if family=="random" else 3, replace=False)
            else:
                i,j = grid[rng.integers(len(grid))]
                cols = [i,j]
            for col in cols:
                val = rng.integers(64,193)*rng.choice([-1,1])/256
                terms.append((row,perm[col],val))
        a = build(terms,m)
        w = 3*n//8
    p = (g.T@g+shift*sp.eye(n,format="csr")).tocsr()
    x = rng.integers(-1024,1025,n)/1024
    y = np.zeros(m)
    y[:w] = rng.integers(32,1025,w)*rng.choice([-1,1],w)/1024
    if family=="ties":
        # Duplicate active faces, near-parallel active pairs, weak and
        # exactly zero multipliers. Equality of signed support is not
        # required for KKT validity here or anywhere.
        t = n//16
        a = a.tolil()
        for i in range(t):
            a[t+i] = a[i]
            a[3*t+i] = a[2*t+i]
            a[3*t+i,perm[i]] += 1/D
        a = a.tocsr()
        y[t:2*t] = y[:t]
        y[3*t:4*t] = np.sign(y[2*t:3*t])/D
    ax = a@x
    l = ax-rng.integers(32,1025,m)/1024
    u = ax+rng.integers(32,1025,m)/1024
    l[y<0],u[y>0] = ax[y<0],ax[y>0]
    if family=="ties":
        l[w:w+t] = ax[w:w+t]
        u[w+t:w+2*t] = ax[w+t:w+2*t]+1/D
    idx = rng.permutation(m)
    a,l,u,y = a[idx],l[idx],u[idx],y[idx]
    q = -(p@x + a.T@y)
    for mat in (p,a,g):
        mat.eliminate_zeros()
        mat.sort_indices()
    return p,a,(q,l,u,x,y),g,shift


def lattice(a,scale):
    t = a*scale
    assert abs(t.data).max()<2**51 and np.array_equal(t.data,np.rint(t.data))
    return t.astype(np.int64)


def gram_check(p,g,shift):
    pi,gi = lattice(p,D),lattice(g,256)
    assert int(abs(gi.data).max())**2*gi.shape[0]+shift*D<2**61
    assert int(shift*D)==shift*D and shift>=0
    assert (pi!=gi.T@gi+int(shift*D)*sp.eye(p.shape[0],dtype=np.int64)).nnz==0
    if not shift:
        # A nonzero full-row minor in a prime field certifies G's row rank.
        b = gi.toarray()%65537
        row = 0
        for j in range(b.shape[1]):
            piv = np.flatnonzero(b[row:,j])
            if not len(piv):
                continue
            k = row+piv[0]
            b[[row,k]] = b[[k,row]]
            b[row] = (b[row]*pow(int(b[row,j]),-1,65537))%65537
            b[row+1:] = (b[row+1:]-b[row+1:,j,None]*b[row])%65537
            row += 1
        assert row==g.shape[0]<g.shape[1]


def integer_rows(a):
    t = lattice(a,D)
    col,values = t.indices.tolist(),t.data.tolist()
    return [list(zip(col[i:j],values[i:j])) for i,j in zip(t.indptr,t.indptr[1:])]


def product(rows,v):
    return [sum(a*v[j] for j,a in row) for row in rows]


class Audit:
    """Integer arithmetic on binary64 input, original unrestricted coordinates."""
    def __init__(self,p,a,sample,g,shift):
        gram_check(p,g,shift)
        self.p,self.a = integer_rows(p),integer_rows(a)
        q,l,u,x,y = sample
        def scale(arr):
            z = arr*(D*D)
            assert np.max(abs(z))<2**51 and np.array_equal(z,np.rint(z))
            return z.astype(np.int64).tolist()
        self.q,self.l,self.u = map(scale,(q,l,u))
        self.opt = None
        passed,errors = self.check(x,y)
        assert passed and not any(errors)

    def check(self,x,y):
        if not (np.isfinite(x).all() and np.isfinite(y).all()):
            return False,[float("inf")]*5
        # Convert both vectors to a shared power-of-two denominator S.
        def ratios(z):
            return [float(t).as_integer_ratio() for t in z]
        xr,yr = ratios(x),ratios(y)
        s = max([D]+[b for _,b in xr+yr])
        x,y = ([a*(s//b) for a,b in z] for z in (xr,yr))
        q,l,u = ([v*(s//D) for v in z] for z in (self.q,self.l,self.u))
        px,ax = product(self.p,x),product(self.a,x)
        r = [h+c for h,c in zip(px,q,strict=True)]
        primal = normal = comp = 0
        for i,row in enumerate(self.a):
            primal=max(primal,l[i]-ax[i],ax[i]-u[i])
            normal=max(normal,abs(ax[i]-min(u[i],max(l[i],ax[i]+D*y[i]))))
            comp=max(comp,abs(y[i]*(ax[i]-(u[i] if y[i]>0 else l[i]))))
            for j,c in row:
                r[j]+=c*y[i]
        value=sum(t*(h+2*c) for t,h,c in zip(x,px,q,strict=True))
        unit=2*D*s*s
        if self.opt is None:
            # Exact KKT, sign and feasibility checked by caller; P=G'G+shift I.
            assert not (primal or normal or comp or max(map(abs,r)))
            self.opt = value,unit
        best,den=self.opt
        scores=[(primal,D*s),(max(map(abs,r)),D*s),(normal,D*s),(comp,D*s*s),
                (abs(value*den-best*unit),unit*(den+abs(best)))]
        return all(v*1000000<=d for v,d in scores),[v/d for v,d in scores]

