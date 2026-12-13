"""Public lateral MPC shaped benchmark. Synthetic states, no vehicle or ROS."""
import hashlib
import numpy as np

N, DT, CP, TAU, LIMIT, LENGTH = 50, .1, .03, .27, .610865, 2.7
NAMES = ("arc", "sweep", "switch")
FRAMES = 40
D = np.eye(N) - np.eye(N, k=-1)
A = np.asfortranarray(np.vstack((np.eye(N), D)))
G = np.diff(np.eye(N), axis=0)
ACC = np.diff(np.eye(N), n=2, axis=0) / DT**2
ENDS = np.zeros((2, N))
ENDS[0, 0] = 1 / CP**2
ENDS[1, :2] = (-1 / DT**2 - 1 / (DT * CP), 1 / DT**2)
SMOOTH = 1e-6 * (ACC.T @ ACC + ENDS.T @ ENDS)


def trajectory(name, j):
    """State at horizon start, exogenous command history, sampled forward reference."""
    t = j * CP
    s = t + DT * np.arange(N)
    sin, cos = np.sin, np.cos
    if name == "arc":
        v, k = np.full(N, 8.), np.full(N, .008)
        e, a = .18 * sin(2*t), .018 * cos(3*t)
        def steer(w):
            return .022 + .018 * sin(3*w)
    elif name == "sweep":
        v, k = 12 + 2.5 * sin(.65*s), .009 * cos(1.35*s + .2)
        e, a = .32 * cos(2*t + .2), .028 * sin(3*t)
        def steer(w):
            return .022 * cos(1.35*w - .1)
    elif name == "switch":
        v, k = 6 + 2 * cos(.9*s), .065 * sin(2.5*s - .4)
        e, a = .46 * sin(4*t + .2), -.08 * cos(3*t)
        def steer(w):
            return .16 * sin(2.5*w - .7)
    else:
        raise ValueError(name)
    return v, k, k.copy(), np.array([e, a, steer(t-.16)]), steer(t), steer(t-CP)


def build(v, k, smooth_k, initial, prev, older):
    # Propagate the zero-input response and the 50 impulse responses together.
    # Solving the trapezoidal system in reverse state order avoids a matrix inverse.
    delta = np.clip(np.arctan(LENGTH * k), -LIMIT, LIMIT)
    slope = v / LENGTH / np.cos(delta)**2
    bias = v * (np.tan(delta) / LENGTH - k) - slope * delta
    state = np.zeros((3, N+1))
    state[:, 0] = initial
    lat, yaw, steer = state
    trace = np.empty((2*N, N+1))
    z = DT / (2 * TAU)
    for i in range(N):
        h = (1-z) * steer
        h[i+1] += 2*z
        h /= 1+z
        a = yaw + (.5 * DT * slope[i]) * (h+steer)
        a[0] += DT * bias[i]
        lat = lat + (.5 * DT * v[i]) * (a+yaw)
        yaw, steer = a, h
        trace[2*i], trace[2*i+1] = lat, yaw
    weights = np.ones(2*N)
    weights[1::2] = .3 * v**2
    weights[-1] += .1
    b, T = trace[:, 0], trace[:, 1:]
    R = 1 + .25 * v**2
    ref = np.arctan(LENGTH * smooth_k)
    ref[np.abs(ref) < np.deg2rad(.5)] = 0
    jerk = .1 * (v[:-1] / DT)**2
    P = T.T @ (weights[:, None] * T) + np.diag(R) + G.T @ (jerk[:, None] * G) + SMOOTH
    P = np.asfortranarray(np.triu(P) + np.triu(P, 1).T)
    history = np.array([(older-2*prev)/CP**2, prev/(DT*CP)])
    q = T.T @ (weights*b) - R*ref + 1e-6 * ENDS.T @ history
    curv = np.interp(abs(k), [.001, .002, .01], [40, 50, 60])
    vel = np.interp(v, [10, 15, 20], [60, 50, 40])
    rate = np.deg2rad(np.minimum(curv, vel))
    u = np.r_[np.full(N, LIMIT), DT*rate]
    l = -u
    l[N], u[N] = prev-CP*rate[0], prev+CP*rate[0]
    return P, q, A, l, u


def fixtures():
    groups = {}
    for name in NAMES:
        seq = [build(*trajectory(name, i)) for i in range(FRAMES)]
        assert all(np.array_equal(a[0], b[0]) == (name == "arc")
                   for a, b in zip(seq, seq[1:]))
        assert all(np.count_nonzero(p[0]) == N*N for p in seq)
        groups[name] = seq
    return groups


def digest(seq):
    h = hashlib.sha256()
    for frame in seq:
        for a in frame:
            h.update(a.astype('<f8', copy=False).tobytes(order='C'))
    return h.hexdigest()


if __name__ == "__main__":
    for name, seq in fixtures().items():
        print(name, digest(seq))
