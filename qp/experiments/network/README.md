# Network: changing sparse rows beyond a single path

This opt-in C++20 solver handles weighted graph edges and overlapping
sparse constraints, not only the N=50 box + first-difference layout.
In a frozen replay at N=24 and N=80, it passed the original-unit checks
on **1,728/1,728 calls without stock fallback**. Its median was
**2.49–10.14× faster** than the best fully verified native control in
each cell. All six cleared the [predeclared gates](PLAN.md).

These were **144 distinct synthetic QPs**, not external application data
or 1,728 independent inputs. They have smooth parameter changes, well
conditioned dense Hessians, known strict interior points and fixed row
sparsity per sequence. Neither stock nor its defaults changed. This is
not a claim of broad dominance.

[Header](network.hpp) · [Input and numerical guard](problem.hpp) ·
[Cases](cases.py) · [Exact audit](audit.py) · [All 72 cells](result.json)

## Checked reuse time

Microseconds, p50 / nearest-rank p95, including setup, updated matrix
values, solve, output copies, fallback if needed, floating-point checks
and release. Each cell has 24 ordered frames in 12 repetitions, starting
from an empty workspace in every repetition. Best control minimizes
each metric independently over the eligible subset of 11 controls.
All winners were HPIPM dense SPEED: S9 on the exchange24 and rolling24
medians, S12 on all other medians and all tails.

| Case | N / rows | Network | Stock xqp | Best control | Best / Network p50, p95 |
|---|---:|---:|---:|---:|---:|
| exchange | 24 / 62 | 3.99 / 6.71 | 228.20 / 432.64 | 20.26 / 53.84 | 5.08×, 8.02× |
| exchange | 80 / 222 | 28.95 / 103.82 | 1413.35 / 2839.64 | 293.58 / 543.34 | 10.14×, 5.23× |
| rolling | 24 / 56 | 4.77 / 32.75 | 216.54 / 429.76 | 18.28 / 48.14 | 3.83×, 1.47× |
| rolling | 80 / 196 | 47.98 / 214.27 | 1384.30 / 2001.68 | 248.51 / 437.48 | 5.18×, 2.04× |
| basket | 24 / 48 | 6.56 / 30.21 | 284.85 / 473.41 | 16.35 / 39.87 | 2.49×, 1.32× |
| basket | 80 / 160 | 75.29 / 255.77 | 204.32 / 1879.65 | 194.83 / 410.30 | 2.59×, 1.60× |

The gains are smallest on general signed baskets. Even the strong
median result does not imply a cold win: on basket24 the first frame
took 39.53 µs vs 38.42 for S12. The first two time columns below are
the candidate's first-frame median and mean across **all** frames. The
last two columns count the average active rows in its final proposal.

| Case | First µs | Mean µs | Mean projections | Eliminated | Schur rows |
|---|---:|---:|---:|---:|---:|
| exchange24 | 35.82 | 7.46 | 1.88 | 12.21 | 0 |
| exchange80 | 110.45 | 38.37 | 2.46 | 34.63 | 0 |
| rolling24 | 57.14 | 10.65 | 1.83 | 8.25 | 1.92 |
| rolling80 | 275.44 | 69.89 | 2.54 | 23.75 | 11.42 |
| basket24 | 39.53 | 9.69 | 2.04 | 3.88 | 6.00 |
| basket80 | 298.80 | 96.77 | 2.46 | 7.46 | 17.63 |

## Solver and inputs

Minimize ½ xᵀPx + qᵀx under l ≤ Ax ≤ u. The solver maintains only
signed active-row guesses between calls. It does not reuse a factor of
a changed matrix.

* Express x = o + Zz, initially x = z. An active box fixes a component.
  A two-entry row eliminates one free coordinate in terms of another
  (or pins it), pivoting on the larger coefficient. Even for weighted,
  branching graphs each original variable depends on at most one
  remaining coordinate. Record the old column of Z and pivot for later
  recovery of the signed multiplier.
* Factor Zᵀ P Z = BᵀB. In the coordinates w = Bz, project the unconstrained
  target onto the remaining active rows with normals R = Aₛ Z B⁻¹, using
  a small system in RRᵀ. Transform back, then reverse the substitutions
  to recover all signed multipliers. Add local maxima of normalized
  violations with disjoint supports and drop wrong-sign guesses.
* Accept only after the original-unit guard. After breakdown, an exhausted
  24-proposal budget, or guard failure, discard the outputs. The
  [adapter](packet.cpp) includes a complete fresh stock solve and recheck.
  A separate repeated/opposite-row smoke test requires that fallback.
  This route can fail on dependent faces; it does not diagnose infeasibility.

The [STL-only headers](network.hpp) use fixed-capacity arrays (solver
334,464 bytes in this build). Require finite disjoint arrays, symmetric
column-major P ≥ I/4, N ≤ 96, N to 288 rows with leading identity boxes
and one to eight sorted nonzeros per row. Reuse assumes stable dimensions
and row identities. The driver also fixes each row's support so OSQP can
reuse its symbolic pattern. No equality, singular, large sparse Hessian
or infeasibility performance claims.

Each sequence uses a committed operating profile c. Its first two box
intervals are disjoint, so **no constant vector is feasible**. The profile
is a witness for the guard and audit only, never a solver initializer.
Costs follow changing forecasts and a diagonal-plus-factor risk matrix.
Line capacities, overlapping weighted windows or signed basket limits
bound deviations from c. Neither the optimizer nor its multipliers are
chosen by the generator. P and every non-box stored A coefficient change
each frame.

## Controls and independent verification

[Stock, OSQP and HPIPM](controls.cpp) and [ProxQP](prox.cpp) use native
APIs. Every method starts with the same dense P, compact ordered rows,
vectors and bounds. The native timer charges initial pattern conversion,
packing, numerical updates, solver construction, release, all attempts,
owned outputs and numerical check. Input generation, external exact audit,
Python dispatch and file I/O are excluded. One discarded pass precedes
12 measured passes, with each method in every order position.

* Stock reconstructs CSR and its workspace each frame. Native OSQP
  double/int caches CSC indices, updates **both** matrices and all
  vectors, and retains iterates. Check intervals 5 and 25 without polish;
  1, 5, 10 and 25 with polish; 4,000 iterations maximum. Dense ProxQP
  updates P, A and vectors with previous-result warm starts.
* HPIPM packs boxes directly and other rows as general inequalities;
  warm start 2 after the first frame, 80 iterations. SPEED S9 uses 1e−9
  throughout; SPEED S12 and BALANCE B12 use 1e−12 for complementarity.
  Stock, OSQP and ProxQP use 1e−9 absolute and relative tolerances.
* For every call the separate [audit](audit.py) first verifies P ≥ I/4
  by exact diagonal dominance and strict interiority by integer arithmetic.
  It checks primal violation, projected normal, signed complementarity,
  scaled stationarity and normalized objective-interval width, all at
  1e−6, on the actual binary64 problem. The lower objective bound is the
  Lagrangian at the returned point minus twice its squared gradient norm;
  the upper uses the smallest retraction toward c needed for feasibility.
  This proves the interval, not exact feasibility of the returned point.
  [Direct rational tests](test_audit.py) cross-check the integer scaling.
* Of 20,736 measured calls, **20,652 passed**. All 84 misses were S9
  projected-normal failures, also rejected by the timed guard (status
  −100). Failed calls remain in the latency statistics. S12 and B12
  passed every call. Worst Network stationarity was below 2.83e−15;
  worst normalized objective width was below 7.16e−17.
* The separate untimed matrix-update smoke changes A alone, then P alone,
  and checks the primal moves for every adapter. One ProxQP return there
  missed normal, complementarity and width despite solver success. The
  smoke preserves that miss; no measured failure is waived.

## Reproduce

One shared Linux AMD EPYC 9V74 host, pinned to CPU 0 (98.02% core and
98.78% aggregate idle over the guard second), 4 GiB address space,
480 s watchdog. GCC 14.2, Python 3.12.16. Timings are observations,
not real-time guarantees or confidence intervals. Seed drawn once after
the source freeze; separate development seeds exercised the same families.

From this directory, the first two commands need only coreutils and
Python stdlib. For the build, follow the [native pin instructions](../../lateral/native/README.md#reproduction)
through building the two pinned static libraries, keeping work, HPIPM,
BLASFEO and PY exported. Use the same [package versions](../../lateral/native/native.json).
No third-party solver code is linked into the standalone header.

```sh
sha256sum -c frozen.sha256
python3 -B score.py result.json

set -eu
export OPENBLAS_NUM_THREADS=1 OMP_NUM_THREADS=1 MKL_NUM_THREADS=1
sh build.sh "$work/build"
c++ -std=c++20 -O2 -ffp-contract=off -Wall -Wextra -Werror -pedantic \
    smoke.cpp -o "$work/smoke"
"$work/smoke"
c++ -std=c++20 -O1 -ffp-contract=off -fsanitize=address,undefined \
    -fno-sanitize-recover=all -fno-pie -no-pie -fno-omit-frame-pointer \
    smoke.cpp -o "$work/smoke-san"
ASAN_OPTIONS=detect_leaks=0 "$work/smoke-san"
"$PY" -B test_audit.py
"$PY" -B bench.py "$work/build/network.so" --smoke
ulimit -v 4194304
taskset -c 0 timeout -s KILL 480 "$PY" -B bench.py \
    "$work/build/network.so" --seed 0x7e4b167ec61de2ff \
    --output "$work/run" > "$work/run.log"
"$PY" -B score.py "$work/run/result.json" "$work/run/calls.jsonl"
```

The scorer checks the aggregate and reconstructs the rankings. With
local call logs it also rebuilds every cell from the individual records.
The original binaries, call logs and reference libraries are not bundled.
