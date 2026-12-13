# Signed support feasibility probe (development diagnostic only)

**Pre-execution freeze:** one seed 715039; no public, prior confirmation or heldout test inputs.
This is a standalone test instrument, not part of `Solver`, not a v17 solver
and not evidence of a deployable speedup. No incremental downdates, Newton line
search, production stopping logic or fallback is implemented here.

## Question and cutoff

Could knowing exactly which faces bind make even one active-only factorization
and up to two fixed-set residual corrections cheap enough to investigate a real
support-finding algorithm? Compare two deliberately privileged runs against the
fastest independently verified external solver per group. A group passes the
cost screen only when the cheaper verified oracle median **including conversion**
is ≤2/3 of that control. Absent eligible oracle, absent valid control, excessive
time, unsafe fill or inaccurate correction count as misses. **Stop if ≥2 of
four singular-dense groups OR ≥2 of four linked-sparse groups miss.** Passing
earns review only, never a speed claim. Neither failure nor success bounds
other algorithms, pivot strategies, representations, accuracy targets or hardware.

Separately test one causal predictor. It receives no labels, witnesses, timing
feedback or control solution. Its work is fully charged, including writing the
support trace; identifying the support by other methods could be cheaper or more
expensive. Wrong support is a diagnostic, not automatic rejection: a different
dual minimizer can be legitimate. Every returned candidate still needs to pass
all objective and KKT checks. Report failed causal trials too, with raw wall
times, not certified speed ratios.

## Fresh cases and truth

`support_cases.py` defines all 14 unrelated draws using distinct NumPy seed
sequences by family and size. These **are planted** so signed support and
objective truth are available exactly. They are neither naturally occurring
nor unplanted random objectives. Generate `m=3n/2` bound rows, dyadic random
x*, signed y* and inactive margins; set the active edges to Ax* and derive
q = −Px* − Aᵀy*. Shuffle all rows. Validate the witness using exact integer
KKT in original coordinates. Check P = GᵀG + μI on its integer lattice and,
for singular cases, verify G has full row rank modulo 65537. Thus x* is
globally optimal without assuming a unique solution, relying on returned
residuals or estimating curvature from a small numerical eigenvalue.

- Dense mixed A and independent dense Gram factors, n=96/192: exactly
  rank n/4 with 7n/8 signed faces; rank 3n/4 with n/2; SPD with shift
  1/64 and n/3. No singleton box rows or designated diagonal block.
- n=256/768: shuffled weighted grid Hessian with 1/16 or 1/3 nonlocal
  constraint slots and shifts 1/8 or 1/1024; random weighted-edge Hessian
  and five-column random rows (1/16); adverse grid with duplicates,
  near-parallel rows, tiny multipliers, weakly active zero-multiplier ties
  and near-active gaps (1/4096). Each has 3n/8 nonzero witness multipliers.

## Paths and cost

- `oracle1`, `oracle2`: only sign(y*) is supplied, never x* or y*.
  Start at zero; perform exactly one or two corrections, respectively.
  The best eligible measured path benefits from an additional per-case
  hindsight selection. Neither is deployable as measured.
- `causal2`: starting at zero, estimate dominant eigenvalues of P and AᵀA
  with eight deterministic power iterations each. Use τ=.85/λP and
  η=.40/(τ λA), for 64 fixed primal-dual predictor steps:
  z=Ax+y/η, y'=η(z−clamp(z,l,u)), x'=x−τ(Px+q+Aᵀ(2y'−y)).
  These are estimates, not certified spectral bounds. Reject nonfinite or
  oversized states; choose sign(y) at step 64 only, keeping the predicted
  x,y. Do not adapt runtime based on truth. Offline replay reports
  first exact support hit, start of final all-exact suffix (blank if
  absent), additions/drops (sign switches count as both), signed
  hits at steps 8/32/64 and final extras/misses.
- W is the set of selected rows, b the selected endpoint. Build just
  H=P+σI+A_WᵀA_W/δ with σ=δ=2⁻²⁴. For each correction let r=Px+q+Aᵀy,
  t=A_Wx−b, solve H dx = −r − A_Wᵀ t/δ, then update x←x+dx and
  y_W←y_W+(t+A_W dx)/δ. No clipping, dropping or hidden extra correction.
  This is a shifted factor for the **unshifted** residual, not a proof of
  convergence or a release candidate.
- Dense stores and factors the upper triangle in square storage with v16's
  four-pivot blocked Cholesky arithmetic. Sparse builds active normal cliques,
  performs greedy exact minimum-degree elimination with bounded bitsets,
  coalesces lower contributions and uses v16's compact LDLᵀ. n≤768,
  m≤1536, sparse row width≤12, sparse factor ≤200,000 lower entries.
  Report lower normal slots incl. diagonal and structural zeros, and lower
  factor slots incl. diagonal. Ordering and assembly are inside build time.
- Independent validation outside timing for **all** methods: solver status
  solved (probe: completed candidate), finite vectors, and each of absolute
  max row infeasibility, stationarity, normal-cone residual
  ‖Ax−clamp(Ax+y,l,u)‖∞, absolute signed complementarity, and
  |f(x)−f(x*)|/(1+|f(x*)|) ≤10⁻⁶. The checker converts the actual returned
  binary64 vectors to integers with a common power-of-two denominator,
  evaluates all tests as exact integer inequalities and only rounds CSV
  displays. No certification based on shifted systems or small solver steps.

One isolated process per solver/group with 2 GiB address cap, 10 s to send
the first result packet (discard one + measure three fresh instances).
The harness begins with full P and A in CSR, pinned to a single logical CPU.
End-to-end wall includes triangle/layout changes, setup, owning inputs,
solver calls, collecting copied outputs, destruction and binding overhead,
not generation, optional labels created before timing, interprocess transfer,
or independent audits. Process creation and library loading are not timed.
Probe native time sums input copies/validation, predictor or label copy,
normal build/factorization and correction(s); dedicated output copies and
destruction are charged in wall only. Reference native timings are the
unchanged `compare.py` timers. Only groups passing all three fresh trials
are eligible. Retain timeouts and misses. v16 with cold acceleration is
reported separately, not eligible as external. External controls are OSQP
1.1.3 built-in direct with intervals 1/5/10/25 (no polishing), PIQP 0.8.1
and ProxQP 0.8.4 sparse plus their dense backends on dense cases, all
requested at 10⁻⁸ solver tolerance; objective and residual gates are common.
NumPy 2.5.5, SciPy 1.18.1, Linux x86-64, GCC 14.2, no fast-math.

## Reproduction

From the QP directory at v16 (header SHA-256
`25eb9717b70bb37da41f28789a74c82f7e93603ec360aedfb973a4724f672404`).
Use one available logical CPU; for this run it was CPU 7.

```sh
export OPENBLAS_NUM_THREADS=1 OMP_NUM_THREADS=1 MKL_NUM_THREADS=1
taskset -c 7 g++ -std=c++20 -O3 -march=native -Wall -Wextra -Werror -pedantic -fPIC -shared support_probe.cpp -o /tmp/support.so
taskset -c 7 g++ -std=c++20 -O3 -march=native -DXQP_ACCELERATE_COLD -fPIC -shared bridge.cpp -o /tmp/v16.so
taskset -c 7 python support_bench.py --probe /tmp/support.so --xqp /tmp/v16.so > /tmp/support.csv
taskset -c 7 python support_summary.py /tmp/support.csv > /tmp/support-summary.csv
```
