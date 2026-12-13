"""Offline equivalence gate. No optimizer is run, and no timing is collected."""
import ctypes as ct
from hashlib import sha256
import json
from pathlib import Path
import subprocess
import sys
import tempfile

import numpy as np

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import lateral_cases as cases
from lateral_audit import Audit

N = 50
PINS = {
    'lateral_cases.py': '9c87f59c496b87f99bb60db55b33523cfc9e08cc2f1b7bdd5c3ab48c9c1dd70e',
    'lateral_audit.py': '9a4e658fa40b37ab2abb39435c964e6a61b0c5b2d8f802e7657a1df4ae9a8cc4',
}
# The C++ shim copies only plain doubles. Check layout and sizes before writing.
SHIM = r"""
#include "lateral_stage.hpp"
#include <cstring>
#include <type_traits>
using lateral::Horizon;
static_assert(std::is_trivial_v<Horizon> && std::is_standard_layout_v<Horizon>);
static_assert(sizeof(lateral::Stage) == 83*sizeof(double));
static_assert(sizeof(Horizon) == 51*83*sizeof(double));
extern "C" double expand(const double* v, const double* k, const double* sm,
        const double* x, double p, double pp, double* out, double* P, double* q,
        double* A, double* l, double* u) {
    Horizon h;
    lateral::build(h, v, k, sm, x, p, pp);
    std::memcpy(out, &h, sizeof h);
    return lateral::condense(h, P, q, A, l, u);
}
extern "C" void duals(const double* lb, const double* ub, const double* lg,
        const double* ug, double* y) {
    lateral::signed_duals(lb, ub, lg, ug, y);
}
"""


def compile_model(directory):
    src = directory/'test.cpp'
    so = directory/'test.so'
    src.write_text(SHIM)
    subprocess.run(['g++', '-std=c++17', '-O3', '-march=native', '-ffp-contract=off',
                    '-Wall', '-Wextra', '-pedantic', '-shared', '-fPIC', '-I'+str(HERE),
                    str(src), '-o', str(so)], check=True, timeout=60)
    lib = ct.CDLL(str(so))
    lib.expand.argtypes = [ct.c_void_p]*4 + [ct.c_double]*2 + [ct.c_void_p]*6
    lib.expand.restype = ct.c_double
    lib.duals.argtypes, lib.duals.restype = [ct.c_void_p]*5, None
    return lib


def forward(stages):
    """Substitute homogeneous state maps [U;1] into uncondensed stage arrays."""
    # This does not use the sparse structure assumed in the backward C++ pass.
    state = np.zeros((5, N+1))
    quadratic = np.zeros((N+1, N+1))
    identity = np.eye(N+1)
    A, lower, upper = np.empty((2*N, N)), np.empty(2*N), np.empty(2*N)
    for i, raw in enumerate(stages):
        F, B, b, Q, S, R, q, r, C, D, lb, ub, lg, ug, c = np.split(
            raw, [25, 30, 35, 60, 65, 66, 71, 72, 77, 78, 79, 80, 81, 82])
        F, Q = F.reshape((5, 5), order='F'), Q.reshape((5, 5), order='F')
        assert np.array_equal(Q, Q.T)
        if not i:
            assert not np.any(raw[:25]) and not np.any(Q) and not np.any(S)
            assert not np.any(q) and not np.any(C)
        if i == N:
            assert not np.any(raw[:35]) and not np.any(raw[60:66])
            assert not np.any(raw[71:82])
        quadratic += state.T @ Q @ state
        quadratic[-1] += q @ state
        quadratic[:, -1] += q @ state
        quadratic[-1, -1] += 2*c[0]
        if i == N:
            break
        quadratic[i, i] += R[0]
        quadratic[i, -1] += r[0]
        quadratic[-1, i] += r[0]
        quadratic[i] += S @ state
        quadratic[:, i] += S @ state
        z = identity[i]
        diff = C @ state + D[0]*z
        A[i], lower[i], upper[i] = z[:-1], lb[0], ub[0]
        A[N+i], lower[N+i], upper[N+i] = diff[:-1], lg[0]-diff[-1], ug[0]-diff[-1]
        state = F @ state + np.outer(B, z)
        state[:, -1] += b
    return (quadratic[:N, :N], quadratic[:N, -1], A, lower, upper), quadratic[-1, -1]/2


def direct_cost(inputs, U):
    """Evaluate tracking and history costs via an independent 3x3 linear solve."""
    v, k, sm, initial, prev, older = inputs
    state = np.broadcast_to(initial[:, None], (3, U.shape[1])).copy()
    total = np.zeros(U.shape[1])
    dt, cp, tau, length = .1, .03, .27, 2.7
    for i, (speed, curve) in enumerate(zip(v, k)):
        delta = np.clip(np.arctan(length*curve), -.610865, .610865)
        slope = speed / (length*np.cos(delta)**2)
        M = np.array([[0., speed, 0.], [0., 0., slope], [0., 0., -1./tau]])
        rhs = (np.eye(3) + dt/2*M) @ state
        rhs[1] += dt*(speed*(np.tan(delta)/length-curve) - slope*delta)
        rhs[2] += dt*U[i]/tau
        state = np.linalg.solve(np.eye(3) - dt/2*M, rhs)
        total += state[0]**2 + (.3*speed**2 + (.1 if i == N-1 else 0.))*state[1]**2
    ref = np.arctan(length*sm)
    ref[abs(ref) < np.deg2rad(.5)] = 0.
    total += np.sum((1+.25*v[:, None]**2)*(U-ref[:, None])**2, axis=0)
    total += .1*np.sum((v[:-1, None]*np.diff(U, axis=0)/dt)**2, axis=0)
    first = (U[0]-prev)/cp
    total += 1.e-6*((first-(prev-older)/cp)/cp)**2
    total += 1.e-6*((np.diff(U[:2], axis=0)[0]/dt-first)/dt)**2
    total += 1.e-6*np.sum((np.diff(U, n=2, axis=0)/dt**2)**2, axis=0)
    return total/2


def dual_check(lib, frame):
    """Manufactured first-order conditions, not optimizer outputs on the original q."""
    P, _, A, l, u = frame
    x, y = np.empty(N), np.zeros(2*N)
    # Drive to one box and then to the other, activating both signs of rate limits.
    for i in range(N):
        sign = 1. if i < N//2 else -1.
        edge = (u if sign > 0 else l)[N+i] + (x[i-1] if i else 0.)
        x[i] = np.clip(edge, l[i], u[i])
        y[N+i if x[i] == edge else i] = sign*(1.+i/N)
    assert all(np.min(z) < 0 < np.max(z) for z in np.split(y, 2))
    lb, lg = np.split(np.maximum(-y, 0.), 2)
    ub, ug = np.split(np.maximum(y, 0.), 2)
    got = np.empty_like(y)
    lib.duals(*(v.ctypes.data for v in (lb, ub, lg, ug, got)))
    assert np.array_equal(got, y)
    fake_q = -(P @ x + A.T @ y)
    audit = Audit((P, fake_q, A, l, u))
    assert audit.check(x, got)[0] == 'ok'
    assert audit.check(x, -got)[0] != 'ok'


def validate(lib):
    for filename, digest in PINS.items():
        assert sha256((HERE.parent/filename).read_bytes()).hexdigest() == digest
    digests = json.loads((HERE.parent/'replay.json').read_text())['inputs']
    n = np.arange(N)
    U = np.stack([np.zeros(N), .03*np.cos(.3*n), .02*(-1.)**n], axis=1)
    for name, seq in cases.fixtures().items():
        assert cases.digest(seq) == digests[name]
        result = dict(name=name, frames=len(seq), backward_max_abs=np.zeros(5),
                      forward_max_abs=np.zeros(5), max_scaled=0., max_cost_scaled=0.)
        for i, frame in enumerate(seq):
            inputs = cases.trajectory(name, i)
            assert all(z.dtype == np.float64 and z.flags.c_contiguous for z in inputs[:4])
            stages = np.empty((51, 83))
            condensed = tuple(np.empty_like(z, order='F') for z in frame)
            constant = lib.expand(*(z.ctypes.data for z in inputs[:4]), *inputs[4:],
                                  stages.ctypes.data, *(z.ctypes.data for z in condensed))
            direct = direct_cost(inputs, U)
            for label, (data, offset) in [('backward', (condensed, constant)),
                                          ('forward', forward(stages))]:
                err = np.array([np.max(abs(a-b)) for a, b in zip(data, frame)])
                scaled = max(np.max(abs(a-b)/(1+abs(b))) for a, b in zip(data, frame))
                assert np.isfinite(err).all() and err[2] == 0. and scaled < 1.e-10
                assert max(err[3:]) < 1.e-14
                result[label+'_max_abs'] = np.maximum(result[label+'_max_abs'], err)
                result['max_scaled'] = max(result['max_scaled'], scaled)
                P, q = data[:2]
                obj = .5*np.sum(U*(P@U), axis=0) + q@U + offset
                cost_error = np.max(abs(obj-direct)/(1+abs(direct)))
                assert cost_error < 1.e-10
                result['max_cost_scaled'] = max(result['max_cost_scaled'], cost_error)
            dual_check(lib, frame)
        print(json.dumps(result, default=lambda a: a.tolist(), allow_nan=False))


if __name__ == '__main__':
    if not __debug__:
        raise RuntimeError('checks require assertions')
    with tempfile.TemporaryDirectory() as d:
        validate(compile_model(Path(d)))
