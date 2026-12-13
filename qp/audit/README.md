# Adversarial correctness audit

This is a correctness check on deliberately difficult tiny problems, **not** a
speed benchmark or a comparison with other solvers. Every case stays in the
denominator, including iteration limits and numerical failures.

## Reproduce from the repository root

Use Python 3.12, NumPy and a C++20 compiler. No reference solver is required.

```sh
python3 -m pip install numpy==2.5.5
OPENBLAS_NUM_THREADS=1 OMP_NUM_THREADS=1 python3 -B qp/audit/run.py \
  --header qp/qp.hpp --cxx g++ --output summary.json --details rows.jsonl
```

The script builds `driver.cpp` against a temporary copy of the supplied header
and sends only the problems and tolerances to the solver. The executable
returns round-trip decimal representations of its binary64 outputs.
`v4.json` records the header digest, compiler flags, input digests and all
status counts for the audited snapshot. The run used Linux x86-64, one CPU
core, GCC 14.2.0, Python 3.12.16 and NumPy 2.5.5. Compare the header digest
before attributing a result to a later revision. No external data is needed.

## Coverage

Each tolerance uses the same 391 cases: 68 independent small QPs including
12 planted ones (seed 972126), 83 cancellation and certificate tests, and
two 120-solve sequences with changing costs and bounds (seed 7213507).
Each sequence reuses its solver with fixed matrices: one positive definite
Hessian and one singular PSD Hessian. Dimensions range from 1 to 7 variables.
The suite includes nearly dependent constraints, one-sided and box constraints,
singular objectives, tiny coefficients and cancellation up to 10^125.

| Result | 1e-7 | 1e-4 |
|---|---:|---:|
| Solved, passed numerical KKT checks | 261 | 272 |
| Primal infeasible, exact certificate | 46 | 45 |
| Dual infeasible, exact certificate | 17 | 17 |
| Iteration limit | 66 | 56 |
| Numerical failure | 1 | 1 |
| Profile limit | 0 | 0 |
| **Cases** | **391** | **391** |
| Correct status and residuals or certificate | 321 | 330 |
| **Also within objective tolerance** | **320** | **323** |

The last two rows are cumulative gates, not extra cases. Three and four
respectively of the reported solutions satisfy the residual tolerance but
have exactly contradictory duplicate equalities. The status gate rejects
them. The objective gate then rejects one and seven more. For example, at
1e-4, `core/near_eq_13` meets the residual checks with objective 0.00129
even though its two equalities force x = (−1, 1) and the optimum is 1.
Small constraint errors need not imply small objective errors.

## Reduced predictor/corrector snapshot

[The v5 rerun](v5.json) uses the same cases and gates. At 1e-7 / 1e-4,
it returned 278 / 281 numerically checked solutions, 63 / 62 exact
rays, 49 / 47 iteration limits and one numerical failure per tolerance.
Three / four tolerance-level solved results conflicted with exact
infeasibility, and four / five other solved cases failed the objective
gate. After all gates, v5 passed **334 of 391** at each tolerance,
up from 320 and 323 in [v4](v4.json). This deliberately adversarial
small-instance audit says nothing about speed or larger sparse performance.

## Sparsity-aware factorization snapshot

[The v6 rerun](v6.json) passes 359/391 at 1e-7 and 360/391 at
1e-4, including 79 exact rays at each tolerance. Every returned
solution or certificate passed all gates, with no tolerance-level
status mismatch or objective miss in these fixtures. The remaining
cases are 31 and 30 iteration limits and one numerical failure per
tolerance. Compare source hashes; this does not establish correctness
beyond the tested cases.

## Ordering and Schur solver snapshot

[The v7 rerun](v7.json) reproduces the v6 counts, including the same
359/391 and 360/391 objective-gated results and 79 exact rays at each
tolerance. The v7 source digest differs; the fixture digests do not.
The test does not measure the additional sparse paths at large sizes.

## Dense-path snapshot

[The v8 rerun](v8.json) again reproduces the v6/v7 counts on this tiny
adversarial suite: 359/391 and 360/391 including 79 verified exact rays
at each tolerance, with no bad entries among returned outcomes. There
remain 31 and 30 iteration limits and one numerical failure per tolerance.
See [dense-case experiments](../V8.md) for a separate test of the new path.

## Active incidence-graph snapshot

[The v9 rerun](v9.json) reproduces the v6–v8 adversarial counts:
359/391 and 360/391 pass all gates, including 79 exact rays at each
tolerance. See [v9 stress tests](../V9.md) for a separate exercise of
the new incidence-graph solver on planted problems and its timeouts.

## Signed difference-cycle snapshot

[The v10 rerun](v10.json) retains the v6–v9 adversarial counts,
359/391 and 360/391, including 79 exact rays at each tolerance.
The separate [signed-cycle exact checks](../V10.md) report the
new certificate cases and unsupported inputs; neither result
is a timing comparison.

## General-row sparse snapshot

[The v11 rerun](v11.json) retains the v6–v10 adversarial counts
of 359/391 and 360/391, including 79 checked exact rays at each
tolerance. The [v11 stress report](../V11.md) separately covers
planted sparse cases and comparison failures.

## Unplanted-objective snapshot

[The v12 rerun](v12.json) retained the v6–v11 adversarial counts
of 359/391 and 360/391, including 79 exact rays at each tolerance.
[Revision 12's benchmark](../V12.md) separately reports native
timings with unplanted objectives, independent duality-gap bounds,
and warm-case losses.

## Dense bounded-core snapshot

[The v13 rerun](v13.json) retains 359/391 and 360/391 on the
adversarial suite, including 79 checked exact rays at each tolerance.
[The dense study](../V13.md) separately tests singleton pinning,
large bounded rows, and non-target regressions.

## Dense singleton-reduction snapshot

[The v13 rerun](v13.json) retains 359/391 and 360/391, including
79 verified rays at each tolerance, on the unchanged adversarial
suite. The [separate v13 tests](../V13.md) cover original-unit
duality checks and timings for the bounded dense path.

## Changing active sets snapshot

[The v14 rerun](v14.json) retains the same adversarial counts
(359/391 and 360/391, including 79 checked exact rays at each
tolerance). The [sequential QP evidence](../V14.md) is separate
and explicitly includes the cold-setup regressions.

## Checks

Python fractions represent the **actual binary64 inputs and outputs** exactly.
Analytical witnesses are verified before scoring: zero KKT residuals for
optima, or a strict separating/descent ray. No particular minimizer is
required when the solution is nonunique.

* Let z = Ax and w = clip(z + y, l, u). Each bound violation and each
  |z − w| must be at most t (1 + max(|z|, |w|)) in that row. For each
  stationarity component the analogous scale uses the largest magnitude of
  the corresponding entries of Px, q and Aᵀy. Both solver tolerances equal t.
* A primal infeasibility ray v must satisfy Aᵀv = 0 and have strictly negative
  support over [l, u]. A dual ray d requires Pd = 0, qᵀd < 0 and Ad in the
  recession cone of [l, u]. These tests have no rounding allowance. The
  unbounded fixtures also have the feasible base point x = 0.
* For an optimum, the extra gate is |f − f*| / (1 + |f*|) ≤ t. Valid
  certificates need no objective test. Limits never pass either gate.

The script exits nonzero for an invalid witness, numerical KKT failure or
invalid returned certificate. Read the coverage counts even on exit zero:
incomplete solves, tolerance-level status mismatches and objective misses
are reported separately. The optional details file has one record per case
and tolerance. It reports normalized residuals, not timings.
