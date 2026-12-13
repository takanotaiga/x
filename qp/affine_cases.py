"""AFFINE_PROTOCOL.md cases and independent exact original-unit checks."""
from fractions import Fraction as F
from hashlib import sha256

import numpy as np
from scipy import sparse as sp

TASKS = (("dense",96,"affine"), ("dense",192,"affine"),
         ("sparse",192,"affine"), ("sparse",768,"affine"),
         ("dense",96,"none"), ("sparse",768,"none"),
         ("sparse",192,"unsupported"), ("graph",768,"difference"))
MASK = (1<<64)-1
D = 65536  # P, A normalized to this denominator in the verifier


class Stream:
    def __init__(self,index):
        self.s = 803821+1009*index

    def __call__(self,k):
        self.s = (self.s+0x9e3779b97f4a7c15)&MASK
        z = self.s
        z = ((z^(z>>30))*0xbf58476d1ce4e5b9)&MASK
        z = ((z^(z>>27))*0x94d049bb133111eb)&MASK
        return (z^(z>>31))%k

    def perm(self,n):
        p = list(range(n))
        for i in range(n-1,0,-1):
            j = self(i+1)
            p[i],p[j] = p[j],p[i]
        return p

    def distinct(self,n,count):
        cols = []
        while len(cols)<count:
            j = self(n)
            if j not in cols:
                cols.append(j)
        return cols


def matrix(rows,n):
    vals,cols,ptr = [],[],[0]
    for row in rows:
        for j,c in row:
            if c:
                vals.append(c)
                cols.append(j)
        ptr.append(len(vals))
    a = sp.csr_matrix((np.array(vals,dtype=np.int64),cols,ptr),shape=(len(rows),n))
    a.sort_indices()
    return a


def generate(index):
    family,n,kind = TASKS[index]
    r = Stream(index)
    # Denominators 512 and 1024, respectively. No planted optimal point.
    q = [r(2049)-1024 for _ in range(n)]
    center = [r(1025)-512 for _ in range(n)]
    shift = 0 if family=="dense" else D//16
    if family=="dense":
        g = [[(j,r(81)-40) for j in range(n)] for _ in range(n//4)]
    elif family=="sparse":
        g = []
        for off in (1,7):
            for i in range(n-off):
                w = 32+r(129)
                g.append([(i,w),(i+off,-w)])
    else:
        g = [[(i,2*(64+r(129)))] for i in range(n)]
    gi = matrix(g,n)  # denominator 256
    assert int(max(abs(gi.data)))**2*gi.shape[0]+shift<2**61
    pi = (gi.T@gi+shift*sp.eye(n,dtype=np.int64,format="csr")).tocsr()
    rows,lo,hi = [],[],[]
    def put(row,lower=None,upper=None):
        rows.append(row)
        b = sum(c*center[j] for j,c in row)
        lo.append(b if lower is None else lower)
        hi.append(b if upper is None else upper)
    # Each coefficient is represented over 256, bounds over 2^18.
    if kind!="none":
        for start in range(0,n,16):
            for ids in ((0,),(1,2),(2,3),(4,5),(5,6),(7,8),(9,10),(11,12)):
                if kind=="affine":
                    coeff = [(-512,-256,-128,128,256,512)[r(6)] for _ in ids]
                elif kind=="unsupported":
                    coeff = [768] if len(ids)==1 else [256,-768]
                else:
                    coeff = [256] if len(ids)==1 else [256,-256]
                put([(start+j,c) for j,c in zip(ids,coeff,strict=True)])
    eq = len(rows)
    for j in range(n):
        put([(j,256)],-(2<<18),2<<18)
    for _ in range(n):
        if family=="dense":
            row = [(j,r(65)-32) for j in range(n)]
        elif family=="sparse":
            row = [(j,(2*r(2)-1)*(64+r(129))) for j in r.distinct(n,3)]
        else:
            j,k = r.distinct(n,2)
            row = [(j,256),(k,-256)]
        b = sum(c*center[j] for j,c in row)
        put(row,b-(64+r(449))*512,b+(64+r(449))*512)
    cols,order = r.perm(n),r.perm(len(rows))
    ai = matrix(rows,n)
    def mat(m,scale):
        m = m.tocsr()
        m.eliminate_zeros()
        m.sort_indices()
        assert abs(m.data).max()<2**51
        result=m.astype(np.float64)
        result.data/=scale
        return result
    p = mat(pi[cols][:,cols],D)
    a = mat(ai[order][:,cols],256)
    q,l,u,c = (np.array(v,dtype=np.float64)[perm]/scale for v,perm,scale in
               ((q,cols,512),(lo,order,1<<18),(hi,order,1<<18),(center,cols,1024)))
    audit = Audit(p,a,q,l,u,c,gi[:,cols],shift,cols,rows[:eq],lo[:eq])
    return (p,a,q,l,u),audit


def rank_check(gi):
    """Nonzero minor modulo 65537 certifies full row rank over rationals."""
    b = gi.toarray()%65537
    row=0
    for j in range(b.shape[1]):
        piv=np.flatnonzero(b[row:,j])
        if len(piv):
            k=row+piv[0]
            b[[row,k]]=b[[k,row]]
            b[row]=(b[row]*pow(int(b[row,j]),-1,65537))%65537
            b[row+1:]=(b[row+1:]-b[row+1:,j,None]*b[row])%65537
            row+=1
    return row


def lattice(v,scale):
    shifted=v*scale
    assert abs(shifted).max()<2**51 and np.all(shifted==np.rint(shifted))
    return shifted.astype(np.int64)


def rows(m):
    col,val=m.indices.tolist(),m.data.tolist()
    return [list(zip(col[i:j],val[i:j])) for i,j in zip(m.indptr,m.indptr[1:])]


def multiply(a,x):
    return [sum(c*x[j] for j,c in row) for row in a]


def fingerprint(*arrays):
    h=sha256()
    for arr in arrays:
        h.update(np.ascontiguousarray(arr).tobytes())
    return h.hexdigest()


class Audit:
    def __init__(self,p,a,q,l,u,c,gi,shift,cols,edges,equalities):
        self.sha=fingerprint(p.indptr,p.indices,p.data,a.indptr,a.indices,a.data,q,l,u)
        pi,ai=p.copy(),a.copy()
        pi.data=lattice(p.data,D)
        ai.data=lattice(a.data,D)
        n=len(q)
        assert not (pi!=gi.T@gi+shift*sp.eye(n,dtype=np.int64)).nnz
        self.rank=n if shift else rank_check(gi)
        if not shift:
            assert self.rank==n//4
        self.p,self.a=rows(pi),rows(ai)
        self.q=lattice(q,512).tolist()
        self.lo,self.hi=(lattice(v,1<<18).tolist() for v in (l,u))
        self.center=lattice(c,1024).tolist()
        self.cols,self.edges,self.eq=cols,edges,equalities
        self.strong=bool(shift)
        # Check relative interior and every explicit coordinate box,
        # in the actual permuted problem, without assuming row positions.
        ac=multiply(self.a,self.center)
        boxes=set()
        for row,b,lo,hi in zip(self.a,ac,self.lo,self.hi,strict=True):
            assert (lo==hi and b==lo*256) or lo*256<b<hi*256
            if len(row)==1 and row[0][1]==D and lo==-(2<<18) and hi==2<<18:
                boxes.add(row[0][0])
        assert len(boxes)==n

    def upper(self,x,s):
        # x/s is a stored candidate in permuted order. T/s=144 covers
        # two 4:1 powers-of-two substitutions and two 1:3 substitutions.
        t=144*s
        w=[0]*len(x)
        for j,old in enumerate(self.cols):
            w[old]=144*x[j]
        for edge,b in zip(self.edges,self.eq,strict=True):
            j,c=edge[-1]
            numer=b*(t//1024)-sum(k*w[i] for i,k in edge[:-1])
            assert numer%c==0
            w[j]=numer//c
        w=[w[j] for j in self.cols]
        center=[z*(t//1024) for z in self.center]
        aw,ac=multiply(self.a,w),multiply(self.a,center)
        alpha=F(0)
        for value,inside,low,high in zip(aw,ac,self.lo,self.hi,strict=True):
            low*=t//4
            high*=t//4
            if low==high:
                assert value==inside==low
            elif value<low:
                alpha=max(alpha,F(low-value,inside-value))
            elif value>high:
                alpha=max(alpha,F(value-high,value-inside))
        assert 0<=alpha<=1
        b,d=alpha.numerator,alpha.denominator
        h=[wi*(d-b)+ci*b for wi,ci in zip(w,center,strict=True)]
        t*=d
        for z,lo,hi in zip(multiply(self.a,h),self.lo,self.hi,strict=True):
            assert lo*(t//4)<=z<=hi*(t//4)
        value=sum(xi*(pi+qi*(D//256)*t) for xi,pi,qi in
                  zip(h,multiply(self.p,h),self.q,strict=True))
        return F(value,2*D*t*t),alpha

    def check(self,x,y):
        if not (np.isfinite(x).all() and np.isfinite(y).all()):
            return False,["nonfinite"]*8
        xr,yr=([float(t).as_integer_ratio() for t in v] for v in (x,y))
        s=max([1024]+[b for _,b in xr+yr])
        x,y=([a*(s//b) for a,b in v] for v in (xr,yr))
        q=[c*(D//512)*s for c in self.q]
        px,ax=multiply(self.p,x),multiply(self.a,x)
        r=[a+b for a,b in zip(px,q,strict=True)]
        value=sum(t*(h+2*c) for t,h,c in zip(x,px,q,strict=True))
        primal=normal=comp=slack=0
        for i,row in enumerate(self.a):
            lo,hi=self.lo[i]*(s//4),self.hi[i]*(s//4)
            primal=max(primal,lo-ax[i],ax[i]-hi)
            normal=max(normal,abs(ax[i]-min(hi,max(lo,ax[i]+D*y[i]))))
            term=(ax[i]-(hi if y[i]>=0 else lo))*y[i]
            comp=max(comp,abs(term))
            slack+=term
            for j,c in row:
                r[j]+=c*y[i]
        lower=F(value+2*slack,2*D*s*s)
        if self.strong:
            lower-=F(8*sum(t*t for t in r),D*D*s*s)
        else:
            lower-=F(sum(t*v for t,v in zip(r,x,strict=True)),D*s*s)
            lower-=F(2*sum(map(abs,r)),D*s)
        upper,alpha=self.upper(x,s)
        assert lower<=upper
        width=(upper-lower)/(1+max(abs(lower),abs(upper)))
        scores=[F(primal,D*s),F(max(map(abs,r)),D*s),F(normal,D*s),F(comp,D*s*s),width]
        return max(scores)<=F(1,1000000),[format(float(t),".12g") for t in scores+[lower,upper,alpha]]
