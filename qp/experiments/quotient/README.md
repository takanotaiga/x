# Quotient: scaling, equality cycles and cold starts

**Partial robustness result, not a production replacement.** This
experimental wrapper passed 64/64 primary cold problems, tying stock.
It also passed 14/16 extreme-scale cases where stock returned no solution.
But it refused all 16 feasible problems with a hidden equality and **all
16 strictly feasible asymmetric chains** in a separate start test. No
latencies were measured. Stock and [Network](../network/README.md)
are unchanged.

[Primary plan](PLAN.md) · [Implementation](quotient.hpp) ·
[Exact audit](audit.py) · [Primary counts](result.json) ·
[Start-test plan](STARTS.md) · [Start-test records](starts.json)

## Counts that passed all original-unit gates

Each row contains eight independently generated N=12 and eight N=24
inputs. Every call starts cold; no center, previous iterate or expected
solution enters the driver. Row supports change between instances.

| Family | Quotient | Of those, reduced stock | Original Network | Original stock |
|---|---:|---:|---:|---:|
| Ordinary | 16/16 | 3 | 13/16 | 16/16 |
| Scaled columns and rows | 16/16 | 2 | 16/16 | 16/16 |
| Linked affine cycles | 16/16 | 1 | not applicable | 16/16 |
| Stiff linked cycles | 16/16 | 5 | not applicable | 16/16 |
| Extreme scales, diagnostic | 14/16 | 0 | not applicable | 0/16 |
| Hidden equality, diagnostic | 0/16 | 0 | no witness | 1/16 |
| Asymmetric pairs, separate | 16/16 | 15 | 1/16 | 16/16 |
| Asymmetric chain, separate | 0/16 | 0 | no witness | 5/16 |

* **Reduced stock** is a real second solve on the transformed problem
  after Network declines. It is included in the candidate counts. The
  first four families passed the 15/16-per-family screen with **11**
  reduced stock calls. None of the candidate's 94 successful returns
  across both tests failed the independent audit.
* **Original Network** runs without modifications only when its
  curvature and strict-interior assumptions are met, using the same
  internally discovered witness. It cannot operate directly on explicit
  equalities. Non-applicability is not counted as a solver failure.
* **Original stock** runs independently on every original problem.
  All 16 extreme cases ended in numerical failure (11) or a limit (5).
  All 16 hidden and all 16 long-chain cases returned solver success.
  In 15 hidden and 11 chain cases the audit lacked a provably feasible
  upper point. That is a coverage limitation, not evidence that those
  stock solutions were wrong. The 1 and 5 verified stock returns on those
  families are reported separately, **not** counted as wrapper successes.
* The two extreme lifts rejected by the wrapper (one per size) also
  failed the separate primal and projected-normal checks. Worst normalized
  objective-interval width among accepted primary proposals was below
  6.64e−12. Passing the gate is not exact feasibility of the output.

## What the harder starts revealed

The [first generator](cases.py) makes symmetric boxes. Its 80 inputs
with an explicit relative interior passed the feasibility search after
one sweep. That result alone says little about difficult starts. Two
ordinary inequalities force an undeclared equality in each hidden case;
a strict point cannot exist under that representation.

The [separately frozen test](starts.py) keeps every solver and guard
byte fixed. It displaces the box midpoints in thin difference corridors.
The generator verifies **both** strict feasibility and infeasibility of
the box midpoint using exact arithmetic; the feasible profile stays in
the generator. Disjoint pairs needed 11 projection sweeps each, and the
reduced stock solver did most of the work. Every long chain reached the
128-sweep limit without finding a witness. The chain screen therefore
**failed**. A refused search is not an infeasibility certificate.

## Mechanism and limitations

1. Choose a diagonal power-of-two change of variables T from the Hessian
   diagonal. Bound TPT below by μI using diagonal dominance. Require
   exact exponent shifts, round the floating-point margin conservatively
   and independently recompute the bound in rational arithmetic. The
   wrapper refuses μ below 2⁻²⁶. This is a sufficient test, not a general
   positive-definiteness test.
2. Supported equality rows become signed coordinate differences with a
   power-of-two multiplier and a dyadic offset in scaled coordinates.
   Join each pair of classes, retain shifts and check every redundant
   cycle. In x = T(o + Zz), Z has one unit entry per original coordinate.
   Substitute into the cost and remaining rows, normalize each row and
   scale the cost to meet Network's absolute curvature condition. This
   does not cover arbitrary linear equalities or general rank deficiency.
3. Starting at reduced box midpoints, run up to 128 cyclic projections
   toward slightly inset intervals. Check the lifted relative-interior
   point as well as the reduced one. If successful, try frozen Network.
   If it declines, use stock at 1e−12 on the reduced problem, removing
   the global cost multiplier for that call and restoring dual units.
   Original stock uses 1e−9. This is a quality experiment, **not** an
   equal-settings speed comparison.
4. Round reduced coordinates on a 2⁻⁴⁵ lattice, lift them, undo row and
   objective scaling on the dual, then recover the independent equality
   multipliers by reversing the merges. Check the original input. The
   header's guard is numerical; the separate rational audit is decisive.
   Ignore outputs on refusal.

Finite, symmetric, full column-major P and compact ordered A rows follow
[Network's layout](../network/problem.hpp). Require nondegenerate leading
identity boxes, at most eight entries per row and the wrapper's bounded
scales and shifts. The primary synthetic matrices are diagonal plus small
factors except for the stiff family, which uses a path Laplacian plus
2⁻²⁰ I before column scaling. Column exponents span 0 to 14 (scaled),
−12 to 12 (linked), −10 to 10 (stiff) and −24 to 24 (extreme);
row exponents extend to ±30 in the last case. The extreme diagonal
spread alone implies a spectral condition number above 2⁹⁴. These are
synthetic stresses, not a public application suite.

## Independent objective check

The auditor uses exact fractions of the original binary64 data. At the
**returned** x,y, check primal violation, projected-normal error, signed
complementarity divided by 1+|yᵢ| and componentwise scaled stationarity.
For g = Px + q + Aᵀy and b selected by dual sign, a lower bound is

    f(x) + yᵀ(Ax − b) − ‖Tg‖²/(2μ).

For an upper bound only, traverse each original equality graph with exact
affine arithmetic, fixing one root coordinate per component. If an
inequality is still violated, retract toward the generated witness by
the smallest fraction restoring feasibility. Check all constraints
exactly before using the resulting objective. Without a witness this
still works if the projected point is already feasible. Require every
metric, including (upper − lower)/(1 + max(|upper|,|lower|)), ≤ 1e−6.
The same external audit applies to all three routes.

## Reproduce

GCC 14.2, Python 3.12.16 and NumPy 2.3.5. The full primary and start
runs use distinct seeds drawn once after their respective source freezes.
The primary scorer can check the committed summaries alone, or rebuild
them from the optional locally generated call records. The supplemental
file includes its per-case status and search counts, not problem data.

```sh
set -eu
sha256sum -c frozen.sha256
sha256sum -c starts.sha256
python3 -B score.py result.json
python3 -B starts.py --check starts.json
python3 -B test_audit.py

work=$(mktemp -d)
export OPENBLAS_NUM_THREADS=1 OMP_NUM_THREADS=1 MKL_NUM_THREADS=1
sh build.sh "$work/build"
c++ -std=c++20 -O0 -ffp-contract=off -fsanitize=address,undefined \
    -fno-sanitize-recover=all -fno-pie -no-pie -fno-omit-frame-pointer \
    smoke.cpp -o "$work/build/smoke-san"
ASAN_OPTIONS=detect_leaks=0 "$work/build/smoke-san"
python3 -B bench.py "$work/build/compare.so" --seed 0x9a56f91b370a354 \
    --output "$work/run"
python3 -B score.py "$work/run/result.json" "$work/run/calls.jsonl"
python3 -B starts.py --lib "$work/build/compare.so" \
    --seed 0xf477b8590ffb7ca7 --output "$work/starts.json"
python3 -B starts.py --check "$work/starts.json"
```

The C++ smoke requires rejection of inconsistent and unsupported
relations, indefinite and singular matrices and an unbounded input.
These rejections are not diagnoses of each problem's status.
