# QPLIB: prespecified sparse convex subset

**Inventory only, no results.** The population and gates below precede
matrix access. Freeze the solver digest, adapters and budgets before any
solver sees these instances. Do not change the population after seeing any
solver output. A future run must pin byte hashes of the original problem
and solution files in advance and report source drift or missing files.

## Source and overlap screening

[Metadata](qplib.csv) adapted from the
[QPLIB listing](https://qplib.zib.de/instances.html) and linked instance
pages, retrieved 2026-12-13 UTC. The source is
[CC BY 4.0](https://creativecommons.org/licenses/by/4.0/). Credit:
Furini et al., [QPLIB: a library of quadratic programming instances](https://doi.org/10.1007/s12532-018-0147-4),
Zuse Institute Berlin and GAMS; donors are in the CSV. We selected columns,
renamed them and added eligibility labels. Listing HTML SHA-256:
`91d3a372b211d3f9dfc9ead011e6fcdb613cc5883025c70bfce9139b83f32258`.

Of 453 instances, the [documented type codes](https://qplib.zib.de/doc.html)
select **19** with a convex quadratic objective (D or C), continuous
variables (C), and no constraints, boxes or linear constraints (N/B/L).
All 19 are minimizations: 11 DCL, five CCL and three CCB. The CSV reports
the number of variables bounded on both sides and on one side separately.
Jacobian counts exclude variable bounds; Hessian counts are objective
quadratic terms, one triangle. No convexification or integer relaxation.

* Exclude each n appearing anywhere in the original 138 Maros–Mészáros
  problems using its [pinned table](../PUBLIC.md). This conservative
  heuristic excludes 8559 and 8567, with the same dimensions and sparsity
  as large CVXQP problems but different objective values, and 8938, with
  the same n and near-identical objective as STADAT3. These are possible
  relatives, **not** claims of byte-identical matrices. The rule cannot
  rule out related problems at different sizes.
* Cap nominal n at 300,000 before timing. QPLIB_8547 (1,003,001) and
  QPLIB_9008 (1,009,306) are out of scope, not timing or accuracy failures.
  Their respective Jacobians alone have over six and nine million entries.
* The **14 eligible** rows, sorted by numeric identifier, have 1,546 to
  250,997 variables: eight DCL, three CCL and three CCB. Score every one.
  Do not replace a loader, reference or resource failure with a different
  instance. This is not a result for the two million-variable problems.

## Distinguish feasible points from optima

QPLIB defines SOLOBJVALUE as the objective **at a solution point**, not
generally a certified optimum. Its [news](https://qplib.zib.de/) explicitly
identifies a solution of 9002 as optimal, but that does not establish
optimality for other entries. The table rounds the objectives and reports
small, sometimes nonzero point infeasibility. Never require a solver to match
a worse reference or use any reference for initialization or termination.

Represent each QP as `f(z) = 0.5 zᵀ P z + qᵀz + c`, keeping the constant,
and `l ≤ A z ≤ u`, including bound rows. Preserve scaling and sense, and
respect the file's triangular convention and infinity marker. Use sparse
matrices throughout. In original coordinates:

1. Require solved status, finite primal/dual vectors, and each of the four
   [independent checks](../PUBLIC.md) for feasibility, stationarity,
   normal cone and normalized primal-dual gap ≤1e-6 on every repeat.
   Report failures individually. The ordinary gap is a numerical KKT check,
   not by itself a certified bound in the presence of stationarity error.
2. Independently recompute reference feasibility and objective using the
   published point and original data. Check the point with exact arithmetic
   or directed intervals; if feasibility is established, use its recomputed
   value U as an **upper bound only**. Require
   `max(0, f(x) − U) / (1 + |U|) ≤ 1e−6`. A better value incurs no penalty.
   If reference feasibility cannot be established, report it explicitly,
   use the four numerical checks, and identify the outcome as KKT-only.
   Disclose point and table disagreements, and count cases eligible for
   the additional bound test. Do not silently promote point values to truth.
3. Separately report any verifiable optimality enclosure. Under the source's
   PSD assumption, take `r = P x + q + Aᵀ y` and original variable box B.
   The tangent inequality gives a lower bound for every feasible objective:

   `L = c − 0.5 xᵀ P x − support_[l,u](y) + inf_{z in B} rᵀ z`.

   Select signed endpoints for both box expressions; a zero coefficient
   contributes zero. An unbounded term makes this bound unavailable. Only
   call a gap certified when lower and feasible upper bounds are verified
   in exact or outward-rounded arithmetic. Report their normalized width,
   `(U − L)/(1 + max(|U|, |L|))`, and flag inconsistent bounds. Use a
   tighter verified feasible candidate value when available. A numerical
   KKT pass is not an exact proof or a uniqueness claim.

## Budget and comparison

Use one pinned CPU, single-threaded BLAS and the same native setup plus
first-solve timers, compiler flags, control settings and three independent
cold repeats after one discarded warm-up as in the
[larger-split protocol](../holdout/SCORING.md). Compare one frozen xqp
against OSQP direct, PIQP sparse and ProxQP sparse. Rotate solver order by
problem. Set a 2 GiB process address-space limit. In isolated processes,
budget 60 s per problem for loading and 15 s per solver/problem group,
including validation and warm-up (56 groups, 840 s maximum for solver
groups). Separate any extra exact-arithmetic audit from native timing.
Record load failures for all affected rows, timeouts, limits, crashes and
memory exceptions without timing credit.

Report coverage over all 14 first, distinguishing KKT-only, reference-checked
and certified outcomes. For each control give mutual and one-sided passes,
neither, xqp wins and median reference / xqp native ratio on mutual passes
only. No per-instance choice, censoring failed cases or pooling across
benchmark families. This plan does not establish runtime complexity.
