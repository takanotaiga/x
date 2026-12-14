# Generalization screen: freeze before measuring

A separate opt-in solver for small strongly convex QPs. Leave stock and
the two fixed N=50 experiments unchanged. Eliminate active coordinate
bounds and two-term rows by affine substitution, project remaining
active sparse rows in reduced coordinates and recover signed multipliers.
Cap at 24 proposals; on failure use a full fresh stock solve and guard.

## Workload

* Six cells: N=24 and 80 for exchange on a weighted graph, rolling budgets
  with local differences, and overlapping signed basket exposures. Each is
  24 ordered frames. Dense SPD diagonal-plus-factor P and sparse A values
  change at every transition; retain each sequence's sparse index pattern.
  Include boxes with disjoint intervals, so no constant vector is feasible.
* Generate synthetic profiles, forecasts and capacities without choosing
  optimal primal/dual values. Draw one public random 64-bit seed **after**
  source freeze. Development seeds are not reused. No selection or tuning
  after observing any measured result. These are stylized problems, not
  external field data. No claim of general solver superiority.
* Supply a nonconstant strictly interior profile to the independent checks,
  not to initialization or working-set selection. Require exact proof of
  that profile's strict interior and P >= I/4 on each binary64 problem.

## Contract

Every method begins with identical dense column-major P, compact sorted
sparse rows (including leading identity boxes), q and bounds. Reuse from
empty. Every solver pays for conversions, all setup, changed P/A updates,
iterations, output copies, any fallback, the original-unit numerical
guard and release. Exclude common input creation, Python dispatch, file
I/O and the external exact audit, not any solver preparation. No solver
may precompute numeric data or the input pattern outside its timer.

Include stock xqp, native double/int OSQP (5/25, and 1/5/10/25 with
polish), ProxQP dense, and HPIPM dense SPEED 1e-9 / SPEED and BALANCE
with 1e-12 complementarity as in the earlier native replay. Reuse
iterates where supported. Because dimensions and A now change relative
to the archived implementation, test fresh dynamic adapters including
matrix updates on unrelated untimed problems before scoring.

Require solver success, timed numerical check and untimed independent
integer/Fraction check of original-unit primal violation, projected
normal, normalized complementarity, componentwise scaled stationarity
and normalized objective interval, all <=1e-6. Include failures in
timings and require every measured call verified for eligibility.
Report all failures and full stock fallback counts. No win without
eligible stock and at least one eligible HPIPM configuration.

For each cell require zero candidate fallbacks and >=1.5x median plus
>=1.25x p95 against the **best eligible control per statistic**. Full
generalization gate requires all six cells; report any miss, do not
pool. No production promotion from this one experiment.

Single logical CPU and single thread, CPU and aggregate >=90% idle over
one second just before timing, 4 GiB address space and 480 s watchdog.
One discarded pass then 12 rotated passes, each method in every position,
fresh workspace at the head of each sequence. Median and nearest-rank
p95 over all 288 calls per cell, also report first median and inclusive
mean. No timing retries after observing results.
