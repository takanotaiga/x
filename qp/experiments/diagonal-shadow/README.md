# Rejected experiment: diagonal shadow and sparse contact sweeps

**Replay only. Do not import `trial.hpp` into applications or use it in
place of [the solver](../../qp.hpp).** The experiment failed its speed
screen. A separate analytic counterexample also defeats its objective
accuracy despite small numerical KKT residuals. There is no new solver
option, dispatch change, external-solver comparison or holdout result here.

[Protocol](TRIAL_PROTOCOL.md) · [Frozen source hashes](trial-freeze.sha256) ·
[All 42 cell summaries](trial-dev.csv) · [Counterexample and API checks](trial_check.cpp)

## A small residual is not an objective certificate

This untimed falsification case was added **after** the development screen.
It is neither part of its denominator nor a reason to change the settings.
Use n=32, P block diagonal with 16 copies of `[[1,-1],[-1,1]]`,
`q_j = -2^-30`, A=I, and `-16384 <= x_j <= 16384`. Then

    f(x) = 0.5 sum_k (x_{2k} - x_{2k+1})² - 2^-30 sum_j x_j.

The quadratic term is nonnegative. The linear term is at least
`-32 · 2^14 · 2^-30 = -2^-11`, attained with every component at its
upper bound. This gives the exact minimum. At zero with y=0 the maximum
stationarity error is just `2^-30`, with zero primal, projection and
complementarity errors, but the normalized objective gap is `1/2049`.

The actual trial at `abs_tol=rel_tol=1e-8` preserves identical coordinates
and zero multipliers. Each step advances about `0.8 · 2^-30` along the flat
direction. At the 144-sweep cap it **accepted** a point near zero, with
stationarity `9.31323e-10` but normalized objective error `4.88043e-4`,
well over the `1e-6` audit threshold. The candidate never called its fallback.
This example concerns trial acceptance; it does not compare stock performance.

Bounding the feasible set prevents an unbounded objective, not this error.
For example, with a feasible x, finite coordinate bounds L,U, stationarity
residual `g = Px + q + Aᵀy` and endpoint `b_i` chosen by multiplier sign,
convexity gives

    f(x) - f* <= sum_j max(g_j (x_j-L_j), g_j (x_j-U_j))
                 + sum_{i:y_i != 0} y_i (b_i - a_i x).

Indeed, apply the affine lower bound at x to an optimizer, then bound its
coordinates and signed row products. For x=0 here the first term alone
equals `2^-11`. The prototype does **not** enforce this bound. A small
infinity norm can conceal substantial error across many wide intervals.

## Why try this path?

The [pre-v16 profile](../../AMDAHL.md) put 78.9–86.4% of wall time in
MINRES on six larger nonlocal cases. These are **not** current timing
fractions. The [augmented-metric probe](../../MINRES_WORK.md) reduced
Krylov iterations on some cases but missed the overall work target on
three of four. The [support probe](../../SUPPORT.md) showed that discovering
the signed support could cost more than solving its smaller system.
Instead of separately predicting faces, then correcting them with a
factorization or Krylov iteration, this experiment tried to do both in a
single sparse iteration without a matrix factor.

Write `a_i` for a constraint row. Set

    D_j = max(P_jj, 0.625 (P_jj + sum_{k != j} |P_jk|))
    h_i = a_i D^-1 a_iᵀ
    r   = -D^-1 (q + Aᵀ y).

At each sweep first set `x = r + x - D^-1 P x` using the old x on the
right (just `x = r` for diagonal P). With that curvature correction frozen,
visit selected rows in order:

    z = a_i x + h_i y_i
    y'_i = (z - clamp(z, lo_i, hi_i)) / h_i
    x += D^-1 a_iᵀ (y_i - y'_i)
    r += D^-1 a_iᵀ (y_i - y'_i)
    y_i = y'_i.

The identical increments maintain the shadow r and the frozen surrogate.
In exact arithmetic this coordinate update puts the new row value at
`clamp(z, lo_i, hi_i)`, with the signed dual for that one row. Later
updates can move it again. This is **not** a convergence proof. Full
sweeps visit every row at steps 1–3, multiples of four and the cap;
intermediate sweeps revisit equalities and nonzero duals from the latest
full sweep. One full pass costs O(n + m + nnz(P) + nnz(A)); skipping
inactive rows does not skip the non-diagonal Hessian product.

### Restrictions, rejection and delegation

* The [v16 input contract](../../README.md) still requires PSD P. The wrapper
  checks CSR format, not convexity. It screens sizes, sparsity, coefficients,
  budget and round-to-nearest mode; for example, n must be 24–65536 and
  1 ≤ m ≤ 8n. Above n=384, lower P and A are capped at 24n and 48n entries.
  It bypasses diagonal singleton-only problems, a possible matching pattern,
  and rows with zero or unsafe metric. See [the exact checks](trial.hpp).
* A strict diagonal dominance margin or finite signed singleton intervals
  covering every coordinate is required. Rank deficiency is allowed only
  with the latter cover and safe metrics. Each equality needs a nonzero
  pivot column absent from the other equality rows. Dense shared equalities
  often bypass. Finite intervals, one-sided and free rows are handled;
  non-equality bounds move slightly inward during iteration only. Collapsed
  intervals bypass. The audit always uses the original rows and bounds.
* At most `min(144,max_admm)` sweeps, with guards for range, stagnation
  and at most three posterior audits. The long-double audit checks
  stationarity, signed slack, complementarity and equality residuals.
  It bounds a possible correction at each private equality pivot and
  requires interval slack to cover the induced changes and roundoff.
  These numerical guards neither bound objective error nor replace an
  independent check. Only an accepted trial point is reused on updates.
* Unsupported cases bypass; failed attempts fall back. Both use the original
  solver on the original data, never the shifted bounds. Trial work and a
  delayed constructor are charged if incurred. The wrapper never constructs
  infeasibility or recession certificates. Only the delegate can return
  them; a recession direction means unboundedness if feasible. A limit or
  numerical failure proves neither. Delegate warm state can differ from an
  always-stock sequence. The sweep cap is **not** a joint trial+delegate
  iteration budget. The profile budget is not a process memory cap.

## Frozen development screen

A single run used 14 distinct planted QPs, **not 294 independent problems**.
Two sizes each for six nonseparable families and a separable control. For
each, three cold methods and seven measured calls per method after a
discarded call. The controls were v16 stock and v16 with both cold
acceleration and projected updates enabled. The trial used stock fallback.
The [driver](trial_dev.cpp) independently recomputes all original-coordinate
checks in long double against planted, dyadic KKT witnesses; neither solver
gets labels. Max primal, signed projection, stationarity, signed-side
complementarity and normalized objective gap must each be at most 1e-6.

**All 98/98 calls per method returned solved and passed those checks.**
Trial: 49 accepted, 35 rejected then solved by stock, 14 bypassed.
Among its 49 direct acceptances the worst residuals in the above order
were 7.05e-11, 6.60e-10, 1.72e-12, 3.13e-10 and 5.72e-10 (rounded up).
These cases did not expose the separate failure above.

The fixed test required ≥1.50× solve and ≥1.25× total medians, seven
verified direct acceptances, and both sizes in at least two nonseparable
families without coverage loss. **0/6 families passed both sizes.** Only
links at n=96 passed individually. Ratios below are fastest fully verified
control divided by trial (higher is better), chosen separately for solve
and total. Times are solve-only p50 / p95 in µs; p95 is the maximum of
seven, not a reliable tail estimate. Total includes setup and release.
The [CSV](trial-dev.csv) includes both controls, total p50/p95, status
counts (`0:7` means seven solved), audits and work counters for every cell.

| Family | n | Control | Control µs | Trial µs | Solve | Total | Sweeps | Route |
|---|---:|---|---:|---:|---:|---:|---:|---|
| links | 96 | stock | 183.95 / 249.40 | 87.06 / 231.81 | 2.11× | 2.68× | 88 | accept |
| links | 288 | options | 301.24 / 651.16 | 346.81 / 512.12 | 0.87× | 0.92× | 116 | accept |
| windows | 96 | stock | 35.46 / 36.24 | 38.91 / 49.59 | 0.91× | 0.93× | 28 | accept |
| windows | 288 | stock | 1177.27 / 1560.73 | 1632.06 / 1942.75 | 0.72× | 0.72× | 144 | fallback |
| exposures | 96 | options | 9.44 / 9.66 | 20.39 / 22.07 | 0.46× | 0.53× | 16 | accept |
| exposures | 288 | options | 65.62 / 67.75 | 136.38 / 154.80 | 0.48× | 0.55× | 20 | accept |
| dense | 96 | options | 85.32 / 200.40 | 378.08 / 472.69 | 0.23× | 0.30× | 28 | accept |
| dense | 288 | stock | 1846.30 / 2170.17 | 3354.19 / 3754.01 | 0.55× | 0.59× | 24 | accept |
| chains | 96 | stock | 214.38 / 458.09 | 446.95 / 789.39 | 0.48× | 0.51× | 144 | fallback |
| chains | 288 | stock | 632.46 / 955.46 | 1275.46 / 1389.38 | 0.50× | 0.50× | 144 | fallback |
| rankbox | 96 | stock | 906.93 / 995.97 | 1109.59 / 1274.52 | 0.82× | 0.82× | 144 | fallback |
| rankbox | 288 | stock | 11892.08 / 13589.63 | 12622.70 / 16639.28 | 0.94× | 0.95× | 144 | fallback |
| separable | 96 | options | 1.63 / 1.77 | 1.80 / 1.95 | 0.91× | 0.66× | 0 | bypass |
| separable | 288 | stock | 4.61 / 4.70 | 5.06 / 8.94 | 0.91× | 0.71× | 0 | bypass |

On links 96 the change was not just setup: it replaced one factorization
and 38 Krylov steps with 88 Hessian products and 4,449 row visits instead
of 10,560 for exhaustive sweeps. Solve time itself decreased. At 288 the
control already used no factorization; the trial needed 116 products and
18,324 row visits and lost. Dense 96/288 eliminated 3/4 factors respectively,
but paid 28/24 dense products and 10/9 full constraint scans. Exposures
lost even with no iterative Hessian products. The five rejected cells
all paid 144 extra sweeps. Zero factorizations is not a sufficient cost
model. The counters document different operations, not a causal attribution
to individual microkernels. `iterations` is trial work; `sweeps` repeats
it on accepted calls and otherwise reports v16 sweeps, so do not add
the two indiscriminately.

## Reproduce

From this directory in the repository. The source freeze used a flat
build directory; the command remaps only the existing solver header path.
Historical base `1e60e358b3cddbad293d7208ba5c548ea2e33846`. Use the
hash-pinned `qp.hpp` rather than silently substituting a newer solver.

```sh
sed 's|  qp.hpp$|  ../../qp.hpp|' trial-freeze.sha256 | sha256sum -c -
work=$(mktemp -d)
g++ -std=c++20 -O2 -ffp-contract=off -Wall -Wextra -pedantic -I../.. trial_check.cpp -o "$work/check"
"$work/check"
```

The check intentionally reproduces the objective-gap failure. It also
tests signed contacts, a changed equality, warm-state handling, malformed
inputs, singular bounded problems, lost box cover, exact duplicate-row
contradictions, a recession witness, and cold fallback/bypass against stock.
The check passed normally and under UBSan; the unmodified stock check also
passed. This is not exhaustive or a validation of the method for live use.

For a fresh Linux timing replay choose an allowed idle CPU. The original
used logical CPU 7 (97.5% idle in the two-second preflight), AMD EPYC 9V74,
x86-64, GCC 14.2.0, no fast math, 4 GiB address-space cap and 420 s timeout.
The driver uses GCC's evaluation order for seeded expressions containing
multiple draws; a different compiler can yield different cases. No claim
of identical timings across runs or machines.

```sh
g++ -std=c++20 -O3 -march=native -ffp-contract=off -Wall -Wextra -pedantic -I../.. trial_dev.cpp -o "$work/dev"
python3 -B trial_run.py "$work/dev" "$work/raw.csv" --cpu 7
python3 -B trial_score.py "$work/raw.csv" > "$work/summary.csv"
```

Original pre-run manifest SHA-256:
`4cd690ee553cb5526e809102d80c30a9acf7a431aa6532da45a705ef1a293555`.
Original per-call CSV SHA-256:
`8c008ed2a8d3c2c037a9d6d861b18a700796b3c5ce5d8d943d774448dcf884ea`.
Only the compact aggregates are included. [The reducer](trial_score.py)
expects all seven samples of all three methods in every cell, with no
trimming. The published summary was regenerated byte-for-byte from the
retained raw file. No retuning or second timing pass followed this run.
