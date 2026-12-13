# From-scratch convex QP solver: acceptance criteria

Implement the solver in this repository, not as a wrapper over an existing
solver or a linear-algebra package. Begin with finite-dimensional convex QPs:

```
minimize    1/2 xᵀ P x + qᵀ x
subject to  l ≤ A x ≤ u,   P symmetric positive semidefinite
```

Equality rows use `l == u`; one-sided constraints may have infinite bounds.
Nonconvex global optimization is out of scope for an OSQP-style comparison.

## Correctness before speed

Independently evaluate feasibility, stationarity and normal-cone residuals
in the **original coordinates** after each returned solution. For example
measure violations of the lower/upper bounds, `P x + q + Aᵀ y`, and
`A x − projection_[l,u](A x + y)`. Use the same explicit absolute and
relative acceptance thresholds for all implementations, also report
objective error and solution status. Report results at 1e-4 and 1e-7 or
explicitly explain any capability limit. Do not require identical primal
vectors when the minimizer is not unique. Verify any claimed primal
infeasibility or unboundedness independently using a valid certificate;
an iteration limit or stalled solver is not a certificate and not a speed win.

## Workloads and controls

Use a deterministic spread of tiny and medium dense general QPs, box and
equality problems, poorly conditioned and singular semidefinite Hessians,
structured sparse MPC-style and less structured cases, plus infeasible and
unbounded cases for correctness. Cover both independent cold instances and
sequences of changing bounds/objectives/matrix data. Publish seeds and
instance dimensions, and reserve held-out instances. Validate broader
coverage on a public reference suite, e.g.
[OSQP's benchmark collection](https://github.com/osqp/osqp_benchmarks)
and [Maros–Mészáros via the PIQP suite](https://github.com/PREDICT-EPFL/piqp_benchmarks);
honor the input files' licenses.

Primary reference: [OSQP](https://osqp.org/docs/solver/), native CPU direct
linear algebra. Secondary references: [PIQP](https://github.com/PREDICT-EPFL/piqp)
and [ProxQP](https://github.com/Simple-Robotics/proxsuite) where applicable.
Initial comparison environment: OSQP 1.1.3, PIQP 0.8.1, ProxSuite 0.8.4,
NumPy 2.5.5, SciPy 1.18.1. These are benchmark tools only.
Document actual versions, modes/tolerances, hardware/ISA and threads for each
run. Give each reference a fair robust configuration, not just its defaults.

## Timing

Start each solver from equivalent raw data. Separate input conversion,
initial analysis/factorization, solve, polishing and updates where exposed.
Compare cold setup-plus-first-solve and warm solve/update as distinct
benchmarks. Use native timings or equivalent in-process calls; Python
interpreter startup is not an OSQP solve cost. Benchmark on one pinned CPU
core for the primary comparison; disclose allocations and external work
accounting. Keep failed, timed out and inaccurate rows in the results,
alongside coverage, robust median/tail and per-family speedups. A fast path
on a diagonal box family is one milestone, not evidence of a broad win.
