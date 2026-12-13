# Frozen lateral-QP protocol (before solver measurements)

Scope: independent **Autoware-shaped** offline QP replay only. Not stock Autoware,
not a controller test. No external inputs or solver edits. No tuning/retry after scoring.
Universe 8438ad10e9d2f7c94ba5cf4816b45f3c2de7d3e2, Core fec43005afa4b1203d04f83634954863abf2c244;
xqp header 25eb9717b70bb37da41f28789a74c82f7e93603ec360aedfb973a4724f672404.

Cases: lateral_cases.py, no RNG, no solver feedback. Three 40-frame sequences:
arc (P constant), sweep and switch (P changes every step). 50 variables,
100 rows [I; D]. SHA-256 concatenating little-endian f64 row-major P,q,A,l,u:
- arc a9455b5e0cd0b6c58f11f113a92ad205614d4e17d417d8e40c7064d4b42d2485
- sweep 1c3dc40a37183a31f96b3c4ac71ea301a2f91f8aff0a0920542cc375a6c07177
- switch 84cf2813ad481a5fb35768b7332c2af8e898f56fbbe97f850d8fdc04b047e489

Two independent modes: fresh solver every frame (upstream-like lifecycle);
reuse from frame 2, submitting q,l,u plus changed P each time, xqp rebuilding
on P changes because its API fixes both matrices. No stale-matrix substitution.
OSQP/ProxQP use previous iterate when reused, PIQP uses its own update policy.
Each sequence starts empty. Configurations (other controls library defaults):
- xqp stock and optional accelerate_cold only, -O3 -march=native -ffp-contract=off.
- OSQP 1.1.3 builtin direct, default scaling and adaptive rho, max_iter=4000,
  warm starting enabled; termination intervals 5,25 without polishing and
  1,5,10,25 with polishing. Low-level native Python extension, cached fixed
  pattern allowed, numeric upper P gathered anew on every refresh.
- PIQP 0.8.1 dense, sparse, and dense with I rows as native box.
- ProxSuite 0.8.4 ProxQP dense and sparse.
All use eps_abs=eps_rel=1e-9; PIQP gap tolerances also 1e-9. No tuning.
One discarded then three measured sweeps, cycling configurations, one thread
on a checked idle CPU, 4 GiB address-space cap. Bound replay to 480 s;
if interrupted/incomplete no overall ranking. Untimed smoke on separate inputs OK.

Primary metric per configuration/mode/sequence: p50 (ordinary median) and p95
(nearest rank) across 120 measured frame calls including failures and first setup.
Also record setup/update vs solve/output and steady frame costs. Use monotonic
wall clock in one process, starting with common immutable dense Fortran P,A
and contiguous q,l,u; include conversion, numeric refresh, solver construction/
update and solve, result copies and release at end of lifetime. Exclude fixture
synthesis, shape-only sparsity maps, library loads, independent checks. Report
Python-to-native API cost, not native kernel rankings or vehicle latency.
Do not compare status failures as wins. Only 120/120 verified configurations
eligible; identify fastest eligible external by p50 in each cell, else undefined.

Require exact solved status and finite x,y. Check rounded binary64 problem using
integer/rational arithmetic with original signed y (positive upper). Per component:
bound violation and |Ax - clip(Ax+y,l,u)| <= 1e-6 (absolute); |y*(Ax-b)| <=
1e-6 * (1+|y|) using sign-selected b; |Px+q+A'y| <= 1e-6 *
(1+max(|Px|, |q|, |A'y|)). Verify P >= .25 I by exact residual enclosure
of a floating Cholesky of P-.5 I. Enclose optimum with an exactly feasible
retraction along the segment to a feasible constant vector and the lower bound
f(x)+y'(Ax-b)-2||Px+q+A'y||^2. Require nonnegative width <= 1e-6 *
(1+max(abs(endpoints))). Report all incomplete gates and statuses.
