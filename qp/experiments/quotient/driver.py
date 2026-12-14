import ctypes as ct
from pathlib import Path
import numpy as np

CODES=('ok','domain','curvature','relation','inconsistent','projection',
       'phase','reduced','original','unsupported')
RAW=('ok','network_refusal','equality','curvature','no_witness')


def load(path):
    lib=ct.CDLL(str(Path(path).resolve()))
    lib.compare.argtypes=[ct.c_int]*2+[ct.c_void_p]*8
    lib.compare.restype=ct.c_int
    return lib


def run(lib,case):
    p,q,a,l,u=case
    m,n=a.shape
    assert p.shape==(n,n) and q.shape==(n,) and l.shape==u.shape==(m,)
    assert all(v.dtype==np.float64 and v.flags.c_contiguous and np.isfinite(v).all()
               for v in case)
    xy=np.full((3,n+m),np.nan)
    proof=np.full(1+2*n,np.nan)
    codes=np.full(6,-1,np.int32)
    rc=lib.compare(n,m,*(v.ctypes.data for v in (*case,xy,proof,codes)))
    if rc:
        raise RuntimeError(rc)
    proposal,ready,steps,raw,stock,fallback=map(int,codes)
    return (CODES[proposal],RAW[raw],f'stock_{stock}' if stock else 'ok'),xy,proof,ready,steps,fallback
