# Augmented-block MINRES: reject on total work

**Untimed development screen, not a solver release.** Only one of four
targets passed both thresholds. All six ordinary and six experimental
solutions passed independent original-coordinate verification. There is
no external timing, public input, default change or claim of a speedup.

[Pre-run protocol](MINRES_PROTOCOL.md) · [All 12 solves](minres-work.csv) ·
[All 58 face-correction visits](minres-visits.csv) · [Verdict](minres-verdict.txt) ·
[Plan hashes](minres-plan.sha256) · [Code hashes](minres-freeze.sha256).

## What happened

Each entry compares the ordinary v16 path to the augmented metric. The
two ratios divide **baseline by trial**, per case. Charged work is in
millions of explicitly defined units, not seconds. The four targets must
each reduce cumulative Krylov steps by ≥4× **and** total charged work by
≥2×. Controls can veto a result for lost coverage but cannot substitute
for a failed target.

| Family | n | Steps | Step ratio | Charged work | Work ratio | Verdict |
|---|---:|---:|---:|---:|---:|---|
| blocks | 320 | 1,185 → 338 | 3.51× | 22.058 → 13.926 | 1.58× | fails both |
| blocks | 640 | 1,427 → 243 | 5.87× | 57.756 → 27.085 | 2.13× | passes |
| tree + chords | 320 | 3,490 → 3,152 | 1.11× | 80.584 → 97.119 | 0.83× | fails both |
| tree + chords | 640 | 1,732 → 274 | 6.32× | 320.958 → 284.003 | 1.13× | fails work |
| random + duplicate | 320 | 171 → 171 | 1× | 16.475 → 16.564 | 0.995× | control, refused |
| random + near duplicate | 640 | 4,737 → 4,737 | 1× | 3,140.268 → 3,142.544 | 0.999× | control, refused |

- All 20 target corrections admitted the factor. In tree 320 the second
  transformed run consumed its entire 3,072-step budget. Its restored
  unscaled face residual grew from about 2.66×10⁴ to 6.75×10¹⁶.
  It was rolled back, not accepted. There was no spare budget for an
  immediate ordinary retry. The outer solver continued and verified
  its eventual answer. An SPD metric does not make a chosen saddle
  system consistent or well-conditioned.
- Tree 640 illustrates why the step count alone is misleading. Both
  variants still took 11,512 projected sweeps. The six transformed
  corrections used far fewer iterations, but most work lay outside them.
- Both controls hit the fill guard on every visit: nine refused attempts
  with a first excessive column tail of 65–69, versus the cap of 64.
  Their ordinary iterations and the rejected construction work both
  count. The 640-variable control also needed 18 downstream factorizations
  on both paths. None of the measured outputs claimed infeasibility.
- Even if all candidate-only structural surcharges were ignored, the
  tree 320 and 640 whole-solve arithmetic ratios would still be below
  2× (80.584/86.224 and 320.958/278.791). The rejection does not depend
  on an exact computational price for those extra operations.

## What the instrument measures

The [copy generator](minres_instrument.py) checks v16's SHA-256 and
creates a private header. Its two modes share the same projected sweeps,
active-set policy and iteration ceilings. The [driver](minres_driver.cpp)
also runs the **unmodified** v16 solver on each of the same six cases
and rejects any bitwise mismatch in x, y or returned certificate, status
difference or Krylov, sweep, Newton or factorization count discrepancy.
The reference check is not included in either variant's work score.

The [metric](minres_metric.inc) factors H+BᵀB in the current scaled
coordinates, not the indefinite saddle matrix. The exact represented
Gram construction and positive I/16 shift guarantee positive definiteness
of the mathematical primal block. The numeric factor is floating point,
not an exact-arithmetic solve. The probe uses exact greedy minimum degree,
the original compact LDLᵀ with no dropping, pivot sign/size checks and
a conservative inverse-norm **estimate** from absolute triangular recurrences.
Positive finite pivots alone do not certify convergence. Apply paired
triangular maps to preserve symmetry within each Krylov run. No metric
is reused after a face change. In a transformed run the stopping scale
is tightened by max(1, √‖M‖∞); the true unscaled face residual is checked
after restoration. An unconverged correction must still be finite and
improving, and never certifies the QP on its own. The actual final
validation is in original coordinates.

The [scalar wrapper](minres_count.hpp) counts runtime binary64
arithmetic, unary negations, relational comparisons, finite checks,
absolute values and elementary functions as individual events. Explicit
FMA costs two. Scalar assignments, implicit truth tests, compile-time
constants, memory traffic and general integer operations are not counted.
The trial also pays a surcharge for state backups, term and adjacency
entries, ordering scans and bitset operations, sort comparisons, symbolic
slots and triangular indexing as specified in the source. It is deliberately
asymmetric. This is a **screening proxy**, not FLOPs alone, measured
instructions, latency or a universal complexity ratio.

In the visits table, arithmetic includes the reported construction and
triangular subcounts; do not add them again. Those subcounts exclude
the structural surcharge. The whole-solve score includes work outside
visits, including state backups, projected sweeps, checks and downstream
fallbacks. The `accepted` column in the solve table counts **factor
admissions**, not successful corrections. A refused `fill` row records
the partial symbolic counts at rejection, not an allocated factor.
Zeros for unbuilt condition estimates or unmeasured true face residuals
are placeholders, not proofs of zero error. The `newton` field is the
solver's own counter and can reset after fallback; use the separate
visit log for cumulative corrections.

[Case generation](minres_cases.py) fixes all six inputs and verifies
the integer Gram identity. It reuses the [rational verifier](affine_cases.py)
for the strong-curvature objective interval, with an independent
retraction for the two equality controls. The [one-pass driver](minres_probe.py)
requires solved status and absolute primal violation, stationarity, normal
projection, signed complementarity and relative interval width ≤10⁻⁶.
It checks the stored binary64 values in exact arithmetic before rounding
any CSV fields. All twelve calls passed; maximum projection residual was
below 8.03×10⁻⁸, and maximum relative width below 7.60×10⁻⁹.
The earlier Amdahl examples motivating the thresholds are **not**
measurements of this workload.

## Reproduce the untimed screen

In the QP directory with v16's unchanged header, [the affine generator
helpers](affine_cases.py), GCC 14.2, NumPy 2.5.5 and SciPy 1.18.1.
Use an available logical CPU. The output directory must be fresh.

```sh
sha256sum -c minres-plan.sha256
sha256sum -c minres-freeze.sha256
export OPENBLAS_NUM_THREADS=1 OMP_NUM_THREADS=1 MKL_NUM_THREADS=1
work=$(mktemp -d)
taskset -c 7 python minres_instrument.py --out "$work/measured.hpp"
taskset -c 7 g++ -std=c++20 -O2 -ffp-contract=off -pedantic -Wall -Wextra -Werror -shared -fPIC -I"$work" -I. minres_driver.cpp -o "$work/counter.so"
taskset -c 7 python minres_probe.py --lib "$work/counter.so" --out "$work/out"
```

The gate is not a wall-time test. Different library sort implementations
can change the comparison surcharge. Do not infer full-solver or external
speed from these counts.
