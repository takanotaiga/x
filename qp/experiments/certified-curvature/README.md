# Curvature certificate for strictly convex QPs

This **opt-in C++20 experiment** certifies a normalized objective gap for an
exactly feasible binary64 point. It needs neither a finite box nor a small
rational optimum. All 24 previously refused larger unconstrained SPD cases
passed. **It is not a replacement for the [rational face
solver](../certified-face/README.md)**: it accepted none of that experiment's
144 mixed cases. No default solver, tolerance or prior experiment changed.

## Use

```cpp
#include "curvature.hpp"
namespace c = xqp::curvature;
// P lower triangular CSR; A full CSR. Original binary64 coefficients.
auto r = c::solve(p, a, q, l, u, 1e-7);
if (r.decision == c::Decision::certified) {
    // r.x is certified; r.y is an auxiliary vector, not a dual certificate.
}

// Alternatively, validate points from any source for a fixed P:
c::Prepared fixed(p);
auto decision = fixed.check(a, q, l, u, x, y, 1e-7);
```

`Prepared` owns a copy of P; prepare a new object if P changes. Its
`valid()` means the lower curvature bound was proved, not that any point
has passed. `verify_factor(p, proof)` checks only the curvature proof.
`solve` requires stock success and checks that very x and y; it does not
project x or repair multipliers. No other status proves anything about the
optimum or feasibility. Invalid inputs can throw under xqp's CSR contract.
Use IEEE binary64 round-to-nearest, gradual underflow and no fast math.

## Proof

Let T be diagonal with positive powers of two chosen so that each diagonal
of B = T P T is in [1,4). Seek a positive delta and an L with

```text
R = B - delta I - L L'
R_ii >= sum_{j!=i} |R_ij|  for every i.
```

Symmetric diagonal dominance with nonnegative diagonal makes R positive
semidefinite. Consequently B >= delta I and P >= delta T^-2 in PSD order.
The test first tries L=0. Otherwise floating Cholesky of B - 2 delta I
only **proposes** L, quantized to multiples of 2^-21. The search is bounded
to delta = 2^-2, 2^-4, ..., 2^-22. At most 64 variables, integer entries
bounded by 2^22 in magnitude and exact 64-bit dot products keep the scaled
dot magnitude at most 2^50, exactly representable in binary64. The final
dominance test compares exact dyadics, **not** the rounded B or Cholesky
residual. Failure to find a factor can reject strictly convex problems too.

For f(x) = x'Px/2 + q'x, verify every original row l <= Ax <= u exactly.
For any finite y set b_i to the endpoint selected by its sign, omitting zero
terms and rejecting missing endpoints. Write g = Px + q + A'y. For any
feasible z, the quadratic identity and lower bound give

```text
f(x) - f(z) <= g'(x-z) - (delta/2) ||T^-1 (x-z)||^2 + y'(b-Ax)
            <= ||Tg||^2 / (2 delta) + y'(b-Ax) = G.
```

The second step maximizes a concave quadratic. Strict positive curvature
and a feasible point imply a finite attained optimum f*. It lies in
[f(x)-G, f(x)]. Therefore the interval's distance from zero is at most
|f*|. Accept only if

```text
G <= tau * (1 + max(0, f(x)-G, -f(x))).
```

This proves (f(x)-f*)/(1+|f*|) <= tau in **original units**. The implementation
multiplies through by 2 delta and uses the [box experiment's](../certified-box/README.md)
exact dyadics with the same 288-limb limit. Exceeding the limit rejects.
The preparation uses dense cubic work and quadratic storage; subsequent
point checks are sparse traversals with bounded-width arithmetic.

## Evidence

The [plan](PLAN.md) and [source hashes](frozen.sha256) were frozen before
drawing seed `0x662e0cb4b0ce13f8`. All counts below are generated development
controls at tau=1e-7, not a blind benchmark. A separate Python Fraction
oracle checks exact feasibility, the actual normalized gap against the
exact optimum and the bound itself. It checks diagonal dominance and
independently verifies TPT - delta I is PSD by exact Schur complements.

On the original face sample (seed `0x178a240e805f96dd`):

| Cases | Face result | Curvature result |
|---|---:|---:|
| 144 mixed, including equality and active one-sided rows | 143 exact pairs | 0: 120 infeasible points, 24 no curvature |
| 24 unplanted unconstrained SPD, n=2–5 | 24 exact pairs | 24 certified |
| 24 unplanted unconstrained SPD, n=14–20 | 0 | 24 certified |
| 24 contradictions, 24 recession controls | 48 verified rays | No certificates: 24 non-successes and 24 no curvature |

These are **separate** runs, not a combined dispatch algorithm. The worst
true normalized loss across the 48 curvature accepts was 1.02e-28 (rounded).

On 128 new cases (16 per family, n=10–24):

| Family | Certified | Remaining reason |
|---|---:|---|
| Dense unplanted SPD | 16 | none |
| Scaled tridiagonal SPD | 16 | none |
| Dense SPD with slack rows | 16 | none |
| Active boxes | 0 | 16 stock points not exactly feasible |
| Nearly singular SPD | 0 | 16 no curvature proof |
| Singular | 0 | 16 no curvature proof |
| Indefinite, positive diagonal | 0 | 16 no curvature proof |
| Equality 3x_0=1 | 0 | 16 stock points not exactly feasible |

The three primary new groups passed 48/48 pooled; worst true normalized
loss 7.10e-15 (rounded up). There were no invalid accepts in either run.
The strict original-row test is not suited to general equalities, binding
inequalities with tiny violations or a rounded non-dyadic solution. The
original nearly flat 32-variable singular counterexample is rejected on
curvature grounds, **not solved**. No solver superiority claim follows.

## Verification cost, not QP solve time

One pinned x86-64 CPU, GCC 14.2 -O2, the 24 prior larger unplanted SPD
cases. For each case the stock solve occurred outside the timer. Both modes
checked the identical x, y, tau and original input, including input checks.
The benchmark rotated order across 15 trials, eight checks per measurement,
after warmup. Medians of the 24 per-problem median times:

| Timed operation | Microseconds |
|---|---:|
| Prepare the fixed-P proof alone | 136.53 |
| Prepare and check one point, including setup | 181.91 |
| Check after prior preparation for the same P | 51.71 |

The paired median fresh/cached ratio was 3.55, favoring reuse on all 24.
This measures **only verification** on repeated, identical data. The first
point still pays preparation, changing P loses reuse, and repeated timing
keeps data hot. It is neither a speedup over stock nor a comparison with
OSQP. No external solver is timed.

## Reproduce

From this directory, C++20 and Python 3.12 standard library:

```sh
set -eu
sha256sum -c frozen.sha256
(cd ../certified-face && sha256sum -c frozen.sha256)
out=$(mktemp -d)
flags="-std=c++20 -O2 -Wall -Wextra -Werror -pedantic"
c++ $flags smoke.cpp -o "$out/smoke"
c++ $flags drive.cpp -o "$out/drive"
c++ $flags ../certified-face/drive.cpp -o "$out/face"
"$out/smoke"
python3 -B audit_curvature.py "$out/drive" --previous "$out/face"
python3 -B audit_curvature.py "$out/drive" --seed 0x662e0cb4b0ce13f8
# Optional Linux timing on an allowed logical CPU:
cpu=$(python3 -c 'import os; print(min(os.sched_getaffinity(0)))')
taskset -c "$cpu" python3 -B audit_curvature.py "$out/drive" --timing
```
