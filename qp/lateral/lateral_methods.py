"""Benchmark-only Python adapters. No external library is linked into xqp."""
import ctypes as ct
from types import SimpleNamespace

import numpy as np
import osqp.ext_builtin as oq
import piqp
from proxsuite import proxqp as prox
from scipy.sparse import csc_matrix

from lateral_cases import A, N

METHODS = ('xqp', 'xqp_accel', 'osqp5', 'osqp25', 'osqp1p', 'osqp5p', 'osqp10p',
           'osqp25p', 'piqp_dense', 'piqp_box', 'piqp_sparse', 'prox_dense', 'prox_sparse')
TOL = 1e-9


def load(path):
    global lib
    lib = ct.CDLL(str(path))
    p = ct.c_void_p
    lib.create.argtypes = [p, p, ct.c_double, ct.c_int]
    lib.create.restype = p
    lib.solve.argtypes = [p]*6
    lib.solve.restype = ct.c_int
    lib.release.argtypes = [p]
    lib.release.restype = None


class Pattern:
    """Cache only CSC positions; gather all numeric values at adapter entry."""
    def __init__(self, mask):
        j, i = np.nonzero(mask.T)
        self.indices = i.astype(np.int32)
        self.indptr = np.r_[0, np.cumsum(np.bincount(j))].astype(np.int32)
        self.positions = (i, j)

    def values(self, a):
        return a[self.positions]

    def matrix(self, a, osqp=False):
        v = self.values(a)
        if osqp:
            return oq.CSC(SimpleNamespace(indices=self.indices, indptr=self.indptr,
                                          shape=a.shape, nnz=v.size, data=v))
        return csc_matrix((v, self.indices, self.indptr), shape=a.shape, copy=False)


UPPER = Pattern(np.triu(np.ones((N, N))))
FULL = Pattern(np.ones((N, N)))
ROWS = Pattern(A)


class Adapter:
    def __init__(self, name):
        self.name = name
        self.s = None
        self.box = name == 'piqp_box'
        self.sparse = name.endswith('sparse')

    def close(self):
        if self.s is not None and self.name.startswith('xqp'):
            lib.release(self.s)
        self.s = None

    def prepare(self, frame, changed):
        p, q, a, l, u = frame
        name = self.name
        fresh = self.s is None
        if name.startswith('xqp'):
            if fresh or changed:
                self.close()
                self.s = lib.create(p.ctypes.data, a.ctypes.data, TOL, name == 'xqp_accel')
                if not self.s:
                    raise RuntimeError('xqp constructor')
            self.data = q, l, u
        elif name.startswith('osqp'):
            if fresh:
                st = oq.OSQPSettings()
                oq.osqp_set_default_settings(st)
                st.verbose = 0
                st.eps_abs = st.eps_rel = TOL
                st.max_iter = 4000
                st.warm_starting = 1
                st.polishing = int(name.endswith('p'))
                st.check_termination = int(name[4:].rstrip('p'))
                self.s = oq.OSQPSolver(UPPER.matrix(p, True), q, ROWS.matrix(a, True),
                                       l, u, 2*N, N, st)
            else:
                if self.s.update_data_vec(q, l, u):
                    raise RuntimeError('OSQP vector update')
                if changed and self.s.update_data_mat(UPPER.values(p), None, None, None):
                    raise RuntimeError('OSQP matrix update')
        elif name.startswith('piqp'):
            args = dict(c=q, h_l=l, h_u=u)
            if self.box:
                args.update(h_l=l[N:], h_u=u[N:], x_l=l[:N], x_u=u[:N])
            if fresh or changed:
                args['P'] = FULL.matrix(p) if self.sparse else p
            if fresh:
                self.s = piqp.SparseSolver() if self.sparse else piqp.DenseSolver()
                st = self.s.settings
                st.eps_abs = st.eps_rel = TOL
                st.eps_duality_gap_abs = st.eps_duality_gap_rel = TOL
                st.verbose, st.num_threads = False, 1
                g = np.asfortranarray(a[N:]) if self.box else a
                self.s.setup(G=ROWS.matrix(g) if self.sparse else g, **args)
            else:
                self.s.update(**args)
        elif name.startswith('prox'):
            args = dict(g=q, l=l, u=u)
            if fresh or changed:
                args['H'] = FULL.matrix(p) if self.sparse else p
            if fresh:
                kind = prox.sparse if self.sparse else prox.dense
                self.s = kind.QP(N, 0, 2*N)
                st = self.s.settings
                st.eps_abs = st.eps_rel = TOL
                st.verbose = False
                self.s.init(C=ROWS.matrix(a) if self.sparse else a, **args)
            else:
                self.s.settings.initial_guess = prox.WARM_START_WITH_PREVIOUS_RESULT
                self.s.update(**args)
        else:
            raise ValueError(name)

    def result(self):
        s = self.s
        if self.name.startswith('xqp'):
            q, l, u = self.data
            x, y = np.empty(N), np.empty(2*N)
            code = lib.solve(s, q.ctypes.data, l.ctypes.data, u.ctypes.data,
                             x.ctypes.data, y.ctypes.data)
            names = ['solved', 'primal_infeasible', 'dual_infeasible', 'limit',
                     'numerical', 'profile_limit']
            status = names[code] if 0 <= code < len(names) else f'xqp_error_{code}'
        elif self.name.startswith('osqp'):
            if s.solve():
                raise RuntimeError('OSQP solve')
            r = s.solution
            status = s.info.status
            x, y = r.x.copy(), r.y.copy()
        elif self.name.startswith('piqp'):
            status = s.solve()
            status = 'solved' if status == piqp.Status.PIQP_SOLVED else str(status)
            r = s.result
            x, y = r.x.copy(), r.z_u-r.z_l
            if self.box:
                y = np.concatenate((r.z_bu-r.z_bl, y))
        else:
            s.solve()
            r = s.results
            status = 'solved' if r.info.status == prox.PROXQP_SOLVED else str(r.info.status)
            x, y = r.x.copy(), r.z.copy()
        return status, x, y
