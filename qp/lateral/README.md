# Autoware-shaped lateral MPC QPs: offline replay

Stock xqp verified **720/720 calls**, beating the fastest fully verified external
median in five of six sequence/lifecycle pairs. It lost to dense ProxQP on the
changing-Hessian sweep with API reuse. This is one small application shape,
not broad QP dominance. The optional cold accelerator was a regression on
both changing sequences. No solver code or defaults changed.

These are **120 distinct synthetic QPs**, not 720 independent trajectory samples.
Each sequence has 40 frames, repeated three times per lifecycle. Only the numerical
QP construction was checked against pinned source fragments. This is not a ROS
run, a stock Autoware/OSQP benchmark, or an experiment on a vehicle.

**Native follow-up.** A [separate C/C++ comparison](native/README.md)
adds HPIPM. It finds that stock xqp still beats the eligible OSQP controls
by median in all tested cells, but loses on the changing-Hessian sequences
against stronger native controls. The results below remain specific to
this Python-to-native API and its comparator set.

**Opt-in path solver.** A [separate changing-Hessian experiment](reverse/README.md)
beats the fastest fully verified dense reuse median on sweep and switch
by 5.94× and 6.03×. It loses badly with 18 active bounds. The stock
solver and all earlier results remain unchanged.

A [block-path follow-up](block/README.md) removes all stock restarts on
the 18-contact replay and beats the best eligible median on four new
density and topology sequences. A separate tight-rate case still needs
a stock restart. Both experiments are opt-in and use the same N=50 shape.

## End-to-end API latency

Microseconds, p50 / p95. Timers start at the same dense P, q, A, l, u and
include preparation or refresh, setup, solve, output copies and state release
at the end of each lifetime. Lower is better. The external winner per row
minimizes p50 among configurations passing all 120 calls. Ratio = its p50 /
stock p50, using unrounded samples. OSQP suffix = termination interval;
`p` denotes polishing.

| Sequence | Lifecycle | Stock xqp | Optional accelerate_cold | Best eligible external | Ratio | Best eligible OSQP |
|---|---|---:|---:|---|---:|---|
| arc | fresh | 48.8 / 133.8 | 88.1 / 175.2 | OSQP 25: 348.8 / 442.1 | 7.15× | 25: 348.8 / 442.1 |
| sweep | fresh | 126.5 / 157.3 | 825.3 / 1218.6 | ProxQP dense: 449.9 / 625.0 | 3.56× | 10p: 499.4 / 634.2 |
| switch | fresh | 140.4 / 231.0 | 214.7 / 887.0 | OSQP 25: 429.8 / 634.1 | 3.06× | 25: 429.8 / 634.1 |
| arc | reuse | 22.2 / 113.2 | 21.4 / 108.5 | ProxQP dense: 56.8 / 116.9 | 2.56× | 10p: 133.7 / 540.5 |
| sweep | reuse | 132.1 / 241.3 | 847.5 / 1037.8 | ProxQP dense: 112.0 / 167.5 | 0.85× | 25p: 250.6 / 404.3 |
| switch | reuse | 145.0 / 237.0 | 212.8 / 884.2 | OSQP 10p: 270.1 / 649.2 | 1.86× | 10p: 270.1 / 649.2 |

**Why reuse changes the comparison.** P stays identical on the arc. On sweep
and switch every transition changes P. All methods update q and both bounds;
OSQP, PIQP and ProxQP refresh P numerically. xqp fixes P and A at construction:
its adapter checks P equality and destroys/rebuilds the solver if P changes.
For sweep, the stock median preparation / solve components were 17.3 / 108.7 µs
fresh versus 21.3 / 108.6 µs in reuse. Dense ProxQP went from 359.9 / 98.5 µs
to 19.6 / 91.3 µs. Component medians need not add to the median total.
This identifies a practical gap; it does not demonstrate the effect of a
hypothetical xqp update API.

**Sensitivity to eligibility.** Even ignoring verification stock was faster
than every external fresh median, but the margins shrink: the fastest raw
fresh controls were PIQP box at 236.6 / 244.1 / 236.8 µs (arc / sweep /
switch), verifying only 90 / 96 / 102 of 120. In reuse, dense ProxQP had a
lower raw median on both changing sequences, including switch at 133.5 µs
(93/120 verified). Ignoring verification gives four rather than five stock
wins out of six. No second tolerance search followed the run.

## Gates and coverage

The [frozen protocol](LATERAL_PROTOCOL.md) and [all 78 rows](lateral.csv)
include ineligible configurations. Each p50/p95 includes failures and the
first frame. The CSV separates preparation (including conversion) from solve
and output, and also reports first and subsequent totals. All 9,360 measured
calls returned solved statuses; 8,706 passed independent gates. No missing rows.

| Configuration | Verified / 720 | Failure reason |
|---|---:|---|
| xqp stock, xqp accelerate_cold | 720 each | none |
| OSQP 1p, 5p, 10p, 25p | 720 each | none |
| OSQP 5 / 25 | 624 / 669 | componentwise stationarity |
| PIQP dense, sparse, dense native box | 576 each | normal residual |
| ProxQP dense / sparse | 693 / 672 | normal + complementarity, sometimes width |

The normal check is stricter than a small objective gap alone. For example,
PIQP had maximum normalized objective interval width below 1.6e-9 but a
maximum normal residual near 4e-4. A gate miss here is not by itself a
library bug. Stock maxima were below 4.9e-16 for primal, normal and normalized
complementarity, 3.8e-14 for normalized stationarity and 1.2e-16 for normalized
objective interval width. Both external and xqp gates use the original units.

[The auditor](lateral_audit.py) works on the actual rounded binary64 inputs
and outputs with integer arithmetic and rational bounds. In particular, it
does not assume the rounded Hessian inherited the intended spectrum. It checks
the residual of an approximate Cholesky factor of P − 0.5 I, proving P ≥ 0.25 I.
For upper-positive dual y, choose b = u where y ≥ 0, l otherwise. The Lagrangian at
the reported x minus 2 times its squared gradient norm lower-bounds the optimum.
The upper bound is evaluated after an exact minimal retraction along the
segment toward a strictly feasible constant vector. These checks run after
each timed packet and are not needed by the solvers.

## What was reproduced

- Universe [defaults](https://github.com/autowarefoundation/autoware_universe/blob/8438ad10e9d2f7c94ba5cf4816b45f3c2de7d3e2/control/autoware_mpc_lateral_controller/param/lateral_controller_defaults.param.yaml#L18-L53):
  kinematics model, N=50, dt=0.1 s, steering lag 0.27 s, nominal weights
  including the terminal heading increment, jerk and acceleration. The
  [strict comparison](https://github.com/autowarefoundation/autoware_universe/blob/8438ad10e9d2f7c94ba5cf4816b45f3c2de7d3e2/control/autoware_mpc_lateral_controller/include/autoware/mpc_lateral_controller/mpc.hpp#L420-L425)
  with a zero low-curvature threshold never selects low-curvature weights.
  [Test constants](https://github.com/autowarefoundation/autoware_universe/blob/8438ad10e9d2f7c94ba5cf4816b45f3c2de7d3e2/control/autoware_mpc_lateral_controller/test/test_mpc.cpp#L76-L94) supply a 2.7 m wheelbase,
  0.610865 rad steering bound and 0.03 s control period, not a claim about
  installed vehicle settings. The latter normally come from
  [vehicle configuration](https://github.com/autowarefoundation/autoware_universe/blob/8438ad10e9d2f7c94ba5cf4816b45f3c2de7d3e2/control/autoware_mpc_lateral_controller/src/mpc_lateral_controller_node.cpp#L74-L99).
- [Kinematics](https://github.com/autowarefoundation/autoware_universe/blob/8438ad10e9d2f7c94ba5cf4816b45f3c2de7d3e2/control/autoware_mpc_lateral_controller/src/vehicle_model/vehicle_model_bicycle_kinematics.cpp#L29-L70)
  and [horizon matrices](https://github.com/autowarefoundation/autoware_universe/blob/8438ad10e9d2f7c94ba5cf4816b45f3c2de7d3e2/control/autoware_mpc_lateral_controller/src/mpc.cpp#L701-L808):
  [the independent generator](lateral_cases.py) propagates one nominal
  trajectory and 50 impulse responses by solving the trapezoidal dynamics
  in reverse state order. With lateral and yaw outputs c + T U, it forms
  P = Tᵀ Q T + R1 + R2, q = Tᵀ Q c − R1 Uref + q_acc, **without doubling**,
  for ½ Uᵀ P U + qᵀ U. See [objective and bounds](https://github.com/autowarefoundation/autoware_universe/blob/8438ad10e9d2f7c94ba5cf4816b45f3c2de7d3e2/control/autoware_mpc_lateral_controller/src/mpc.cpp#L842-L870)
  and [history terms](https://github.com/autowarefoundation/autoware_universe/blob/8438ad10e9d2f7c94ba5cf4816b45f3c2de7d3e2/control/autoware_mpc_lateral_controller/src/mpc.cpp#L892-L961). Preceding commands affect
  both the first difference bound and the linear acceleration penalty.
- The [rate map](https://github.com/autowarefoundation/autoware_universe/blob/8438ad10e9d2f7c94ba5cf4816b45f3c2de7d3e2/control/autoware_mpc_lateral_controller/src/mpc.cpp#L1044-L1097) takes the minimum of interpolated
  absolute-curvature and speed limits. The [OSQP adapter](https://github.com/autowarefoundation/autoware_universe/blob/8438ad10e9d2f7c94ba5cf4816b45f3c2de7d3e2/control/autoware_mpc_lateral_controller/src/qp_solver/qp_solver_osqp.cpp#L27-L52)
  stacks I above a first-difference matrix D and stacks angle bounds above
  rate bounds. The first D row bounds U₀ around the prior command over 0.03 s;
  subsequent rows bound Uᵢ − Uᵢ₋₁ over 0.1 s.
- The separately pinned Core adapter passes the
  [upper triangle](https://github.com/autowarefoundation/autoware_core/blob/fec43005afa4b1203d04f83634954863abf2c244/common/autoware_osqp_interface/src/csc_matrix_conv.cpp#L67-L105) to
  [setup](https://github.com/autowarefoundation/autoware_core/blob/fec43005afa4b1203d04f83634954863abf2c244/common/autoware_osqp_interface/src/osqp_interface.cpp#L420-L445). Its 1e-9 drop threshold
  does not remove any nonzero entries here (smallest |Pᵢⱼ| > 0.04).
  The [matrix-taking overload](https://github.com/autowarefoundation/autoware_core/blob/fec43005afa4b1203d04f83634954863abf2c244/common/autoware_osqp_interface/src/osqp_interface.cpp#L532-L546)
  initializes, solves, then resets. Fresh follows this lifecycle only:
  this replay requests common 1e-9 tolerances, **not** the
  [Core settings](https://github.com/autowarefoundation/autoware_core/blob/fec43005afa4b1203d04f83634954863abf2c244/common/autoware_osqp_interface/src/osqp_interface.cpp#L44-L69).
  Reuse is a separate API experiment.

The optional [local verifier](lateral_upstream.py) checks SHA-256 pins on
four Universe files, then temporarily compiles just the relevant numerical
bodies with Eigen and minimal stubs. It compares **before** native CSC
conversion, including the OSQP adapter's argument packing. All 120 frames
matched A exactly. Maximum absolute differences for P, q and either bound
were 3.28e-11, 6.37e-12 and 2.78e-17 respectively (rounded up); max
|difference|/(1+|reference|) < 1.17e-12. This verifies the matrix arithmetic,
not end-to-end equivalence. No third-party code is bundled.

The fixed arc, varying faster sweep and tighter switchback prescribe forward
speeds, curvatures (smoothed = raw), horizon-start errors and command history.
No solver feeds its output back. This excludes reference preprocessing,
delay compensation, adaptive sampling, stopping/reversing, ROS messages,
filters, actuator behavior and closed-loop safety. There are no real drives.

## Reproduction

Linux, single logical CPU 7 on a shared Intel Xeon Platinum 8573C,
GCC 14.2, [recorded Python and package versions](replay.json).
Use a fresh environment with those packages. Eigen 3.4.1 is only for the
optional cross-check. From this directory, with the pinned xqp header one
level up (or adjust the include path) and `PY` pointing to Python:

```sh
export OMP_NUM_THREADS=1 OPENBLAS_NUM_THREADS=1 MKL_NUM_THREADS=1
ulimit -v 4194304
CPU=7  # choose an idle logical CPU
PY=python3
sha256sum -c lateral.freeze
sha256sum ../qp.hpp  # check LATERAL_PROTOCOL.md
taskset -c "$CPU" g++ -std=c++20 -O3 -march=native -ffp-contract=off -fPIC -shared -I.. lateral_adapter.cpp -o lateral.so
taskset -c "$CPU" "$PY" lateral_cases.py
taskset -c "$CPU" "$PY" lateral_replay.py ./lateral.so --smoke
taskset -c "$CPU" "$PY" lateral_replay.py ./lateral.so --output fresh-run > solver.log
```

The separate smoke exercise checks zero and turn signs on three other inputs;
it also reports external gate misses (here sparse ProxQP missed normal and
complementarity on the last smoke frame). The timed entry point refuses a
busy CPU, enforces an eight-minute replay cap, and writes a new directory
including per-call records. The frozen input hashes refer to this platform;
math libraries and BLAS may affect low bits. No source downloads are needed
for the replay. To independently check the construction, supply the pinned
local [Universe revision](https://github.com/autowarefoundation/autoware_universe/tree/8438ad10e9d2f7c94ba5cf4816b45f3c2de7d3e2)
and the include directory that contains `Eigen/Dense`:

```sh
taskset -c "$CPU" "$PY" lateral_upstream.py "$UNIVERSE/control/autoware_mpc_lateral_controller" "$EIGEN_INCLUDE"
```

These are single-host **Python-to-native adapter wall times**. The C++ xqp adapter
owns CSR copies; external packages use their compiled bindings (OSQP via
`ext_builtin`). Shape-only sparse positions can be cached; numeric values are
gathered inside the measured call. Fixture construction, imports, reference
checks, independent audit and file I/O are excluded. Dispatch and wrapper
costs differ; do not interpret this as a native-kernel speedup or a latency
guarantee. Three repeats are not a confidence interval for tail behavior.

