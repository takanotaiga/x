"""Tiny analytic KKT example and malformed witness checks."""
import numpy as np
from audit import Audit, vec

if __name__=='__main__':
    if not __debug__:
        raise RuntimeError('assertions required')
    case=(np.diag([16.,1.]),np.array([-8.,.5]),
          np.array([[1.,0.],[0.,1.],[4.,-1.],[-8.,2.]]),
          np.array([-1.,-1.,.5,-1.]),np.array([1.,1.,.5,-1.]))
    proof=np.array([1.,.25,1.,.125,0.])
    a=Audit(case,proof,True)
    exact=np.array([.25,.5,0.,0.,1.,0.])
    g,m=a.check(exact)
    assert g=='ok' and not any(m.values())
    # A dual supported only on the opposite redundant row is also valid.
    dual=exact.copy()
    dual[-2:]=0.,-.5
    assert a.check(dual)==(g,m)
    dual[-1]=.5
    assert a.check(dual)[0]=='stationarity+width'
    # The upper witness can project to x*, but the input remains infeasible.
    bad=exact.copy()
    bad[1]=.75
    assert a.witness(vec(bad[:2]))==vec(exact[:2])
    assert 'primal' in a.check(bad)[0]
    # No witness is available if this projection still violates a box.
    assert Audit(case,proof,False).witness(vec([2.,7.5])) is None
    assert a.witness(vec([2.,7.5])) is not None
    for i in (0,3):
        invalid=proof.copy()
        invalid[i]+=1.
        try:
            Audit(case,invalid,True)
        except AssertionError:
            continue
        raise AssertionError('invalid proof was not rejected')
    print('rational gates and relative-interior tests passed')
