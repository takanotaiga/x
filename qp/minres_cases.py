"""One frozen, untimed six-case MINRES work probe. No reference timings."""
from affine_cases import Stream,Audit,rows,matrix,lattice,fingerprint,D
import numpy as np
from scipy import sparse as sp

GROUPS=[(kind,n) for kind in ("blocks","tree","expansion") for n in (320,640)]


class StrictAudit(Audit):
    """The strong-convexity branch needs no box-radius bound."""
    def __init__(self,p,a,q,l,u,c,g,cols,edges):
        self.sha=fingerprint(p.indptr,p.indices,p.data,a.indptr,a.indices,a.data,q,l,u)
        pi,ai=p.copy(),a.copy()
        pi.data=lattice(p.data,D)
        ai.data=lattice(a.data,D)
        assert int(max(abs(g.data)))**2*g.shape[0]+D//16<2**61
        assert (pi!=g.T@g+(D//16)*sp.eye(len(q),dtype=np.int64)).nnz==0
        self.strong=True
        self.p,self.a=rows(pi),rows(ai)
        self.q=lattice(q,512).tolist()
        self.lo,self.hi=(lattice(v,1<<18).tolist() for v in (l,u))
        self.center=lattice(c,1024).tolist()
        self.cols=cols
        self.edges=[row for row,b in edges]
        self.eq=[b for row,b in edges]
        for row,lo,hi in zip(self.a,self.lo,self.hi,strict=True):
            z=sum(t*self.center[i] for i,t in row)
            assert (lo==hi and z==lo*256) or lo*256<z<hi*256


def generate(index):
    kind,n=GROUPS[index]
    r=Stream(976603+index*31)
    q=[r(2049)-1024 for _ in range(n)]
    center=[r(1025)-512 for _ in range(n)]
    parent=[0]+[r(i) for i in range(1,n)]
    def signed():
        return (2*r(2)-1)*(32+r(129))
    def link(i,j):
        z=56+r(121)
        return [(i,z),(j,-z)]
    g=[]
    if kind=="tree":
        g=[link(i,parent[i]) for i in range(1,n)]
        g.extend(link(*r.distinct(n,2)) for _ in range(n//16))
    else:
        for i in range(n):
            if kind=="blocks":
                base=16*(i//16)
                js=[i,base+(i+1)%16,base+(i+3)%16]
            else:
                js=r.distinct(n,3)
            g.append([(js[0],192),(js[1],signed()),(js[2],signed())])
    gi=matrix(g,n)
    pi=(gi.T@gi+(D//16)*sp.eye(n,dtype=np.int64,format="csr")).tocsr()
    data,lo,hi,edges=[],[],[],[]
    for i in range(3*n//2):
        if kind=="blocks":
            block=(i%(n//16))*16
            js=[block+j for j in r.distinct(16,3)]
            if i%11==0:
                js[2]=(js[2]+16*(1+r(n//16-1)))%n
            row=[(js[0],256),(js[1],signed()),(js[2],signed())]
        elif kind=="tree":
            j=1+r(n-1)
            k=parent[j]
            h=parent[k]
            while h in (j,k):
                h=r(n)
            row=[(j,256),(k,signed()),(h,signed())]
        else:
            if i<2:
                row=[(0,256),(1,-256),(2,256)]
                if i==1 and n==640:
                    row.append((3,2))
            else:
                js=r.distinct(n,5)
                row=[(js[0],256)]+[(j,signed()) for j in js[1:]]
        data.append(row)
        b=sum(c*center[j] for j,c in row)
        if kind=="expansion" and i<2:
            # Duplicates at n=320. At n=640 subtraction of the first
            # equality fixes x[3], without dividing by the small difference.
            if not i:
                edges.append((row,b))
            elif n==640:
                edges.append(([(3,256)],256*center[3]))
            lo.append(b); hi.append(b)
        else:
            lo.append(b-(64+r(449))*512); hi.append(b+(64+r(449))*512)
    cols,order=r.perm(n),r.perm(len(data))
    def as_float(a,scale):
        b=a.astype(np.float64).tocsr()
        b.eliminate_zeros(); b.sort_indices()
        b.data/=scale
        return b
    p=as_float(pi[cols][:,cols],D)
    a=as_float(matrix(data,n)[order][:,cols],256)
    q,l,u,c=(np.array(v,dtype=np.float64)[perm]/den for v,perm,den in
             ((q,cols,512),(lo,order,1<<18),(hi,order,1<<18),(center,cols,1024)))
    audit=StrictAudit(p,a,q,l,u,c,gi[:,cols],cols,edges)
    return (p,a,q,l,u),audit
