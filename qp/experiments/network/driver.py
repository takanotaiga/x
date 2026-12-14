"""Python glue; all solver clocks and matrix updates are native."""
import ctypes as ct
import numpy as np
from audit import Audit, METRICS
from cases import inputs

METHODS=('xqp','osqp5','osqp25','osqp1p','osqp5p','osqp10p','osqp25p',
         'prox_dense','hp_dense_s9','hp_dense_s12','hp_dense_b12','network')


def load(path):
    lib=ct.PyDLL(str(path.resolve()))
    lib.network_packet.argtypes=[ct.c_int]*4+[ct.c_void_p]*3+[ct.c_int]
    lib.network_packet.restype=ct.c_int
    return lib


def packet(lib,data,method,timed=False):
    a,n,m=data
    assert a.dtype==np.float64 and a.flags.c_contiguous and a.shape[1]==n*n+2*n+19*m
    xy=np.full((len(a),n+m),np.nan)
    stats=np.full((len(a),6),-1,dtype=np.int64)
    ret=lib.network_packet(METHODS.index(method),len(a),n,m,a.ctypes.data,
                           xy.ctypes.data,stats.ctypes.data,int(timed))
    if ret:
        raise RuntimeError((method,ret))
    return xy,stats


def audited(audits,result):
    for i,(a,xy,s) in enumerate(zip(audits,*result,strict=True)):
        gate,metrics=a.check(xy)
        ns,status,fallback,steps,ne,nr=map(int,s)
        d=dict(frame=i,ns=ns,status=status,fallback=fallback,steps=steps,
               eliminated=ne,residual_rows=nr,gate=gate)
        if metrics is not None:
            d.update(zip(METRICS,metrics))
        yield d


def smoke(lib):
    # Vary only the general matrix, then only the Hessian. The optimum
    # must move at each transition: stale updates cannot pass by accident.
    seq=[]
    for a,v in [(1.,1.),(2.,1.),(2.,2.),(.5,2.)]:
        mat=np.vstack([np.eye(4),[a,-1.,0.,0.],[.5,0.,.5,1.]])
        p=np.diag([v,1.,2.,1.])
        q=np.array([-1.8,-2.,-1.,-1.])
        c=np.array([.5,2.,0.,0.])
        l=np.array([0.,1.25,-1.,-1.,-3.,-1.])
        u=np.array([1.,3.,1.,1.,-.75,.75])
        seq.append((p,q,mat,l,u,c))
    audits=list(map(Audit,seq))
    ref=None
    for method in METHODS:
        result=packet(lib,inputs(seq),method)
        rows=list(audited(audits,result))
        print(method,[(r['status'],r['gate'],r['fallback']) for r in rows])
        # ProxQP can miss the independent guard despite success. Preserve
        # that observation. Still require all four matrix refreshes to
        # track the same primal within 1e-5. Never waive a scored failure.
        if method=='prox_dense':
            assert all(r['status'] in (0,-100) for r in rows)
        else:
            assert all(not r['status'] and r['gate']=='ok' for r in rows)
        x=result[0][:,:4]
        if ref is None:
            ref=x
            assert np.all(np.max(abs(np.diff(x,axis=0)),axis=1)>1.e-4)
        else:
            assert np.max(abs(x-ref))<1.e-5
    # Independent deliberately invalid outputs.
    bad=result[0][0].copy()
    bad[0]=10.
    assert 'primal' in audits[0].check(bad)[0]
    bad=result[0][0].copy()
    bad[4:]=0.
    assert 'stationarity' in audits[0].check(bad)[0]
    assert audits[0].check(np.full_like(bad,np.nan))[0]=='invalid'
    # Repeated and opposite rows: a dependent active guess still needs
    # a full stock fallback. Its output must pass both checks.
    c=np.r_[0.,2.,np.zeros(4)]
    edges=[(5,4),(0,4),(2,3),(5,2),(4,2),(0,1),(1,0),(2,5),(3,4),(1,0)]
    eye=np.eye(6)
    a=np.vstack([eye,*[eye[i]-eye[j] for i,j in edges]])
    w=np.r_[np.full(6,.25),np.full(10,.1)]
    f=eye,np.array([-1.,-2.,-1.,-1.,1.,1.]),a,a@c-w,a@c+w,c
    z,=audited([Audit(f)],packet(lib,inputs([f]),'network'))
    assert z['fallback']==1 and not z['status'] and z['gate']=='ok'
    print('dependent-row fallback verified')
