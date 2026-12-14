# Experimental objective certificate for xqp

This is a **primal-only, opt-in experiment**, not a change to `xqp::Solver`,
an automatic PSD test, or a speed result. It targets finite boxes where a
small stationarity residual can coexist with a large objective error.
Ordinary xqp callers pay no extra work. The prototype may be substantially
more expensive when enabled. No timing comparison has been made.

## Contract and use

As for xqp, **the caller must establish that P is positive semidefinite**.
The `AssumePSD{}` tag acknowledges that precondition; it does not check it.
Use the original binary64 data, lower-triangle CSR for P, full CSR for A,
IEEE round-to-nearest with gradual underflow, and no fast math. Input
validation errors throw. Resource exhaustion is not handled as a solution.

```cpp
#include "objective.hpp"
// p, a, q, l, u as in qp.hpp; tau is finite and nonnegative.
auto checked = xqp::objective::inspect(xqp::objective::AssumePSD{},
                                      p, a, q, l, u, existing_stock_result, tau);
auto trial = xqp::objective::solve(xqp::objective::AssumePSD{},
                                  p, a, q, l, u, tau);
```

- `inspect` checks the supplied result without solving again or repairing it.
- `solve` first tries a box corner facing the linear cost. For zero-cost
  coordinates a signed spanning forest of Hessian edges propagates neighbouring
  tilts. This is a proposal, not a structural assumption. It may skip stock
  **only** on an exact zero-gap proof with all original rows feasible.
  Otherwise it calls a fresh default stock solver. If stock missed a singleton
  bound, it can also try clipping inward and rechecking all rows and the gap.
- `Outcome::x` is populated only for a certified primal. `corner_exact`,
  `stock_exact` and `projected_exact` mean zero proven gap. The two
  `*_bounded` decisions prove the tolerance below. There is no polished dual
  or promise of an independently verified KKT residual for a repaired point.
  `Outcome::stock` retains the unmodified raw status and diagnostics when
  available. Its `x` and `y` are **not** trusted outputs of this wrapper.
- `uncertified` does not mean infeasible or suboptimal. Missing finite cover,
  a failed feasibility check, an excessive **upper bound** on the gap, a
  rejected witness, a capacity limit or inconclusive stock status can all
  cause refusal. Failure of a point is not failure of a problem.
- A `separating_ray` proves infeasibility: the returned stock certificate r
  satisfies A'r=0 and the signed endpoint support r'b is strictly negative.
  A `recession_ray` proves Pd=0, q'd<0 and direction compatibility with
  every finite bound. It proves unboundedness **only if primal feasibility
  is established separately**. Rays are checked even without a box.

## Why the gap test works

Let f(x) = x'Px/2 + q'x. Every coordinate must have finite outer bounds
L and U obtained from singleton rows. A floating division only proposes an
endpoint. Exact multiply-back verifies its orientation, with an outward
`nextafter` retry if needed. Unverified bounds are ignored. A loose outer
box weakens the proof but cannot make it optimistic. All original rows
must hold **exactly** at the proposed binary64 x.

For any auxiliary y use b_i = u_i if y_i > 0 and l_i if y_i < 0. Omit
zero terms and reject nonzero terms with missing endpoints. Define

```text
g = Px + q + A'y
G = sum_j max(g_j (x_j - L_j), g_j (x_j - U_j)) + y'(b - Ax).
```

For every feasible z, convexity gives f(x) - f(z) <= (Px+q)'(x-z).
Substitution gives g'(x-z) + y'(Az-Ax) <= G. Since x is feasible and
the feasible set is closed and bounded, the optimum f* is in
[f(x)-G, f(x)]. Let d = max(0, f(x)-G, -f(x)), the distance from this
interval to zero. Thus d <= |f*|. Acceptance requires

```text
G <= tau * (1 + d),   hence   (f(x)-f*) / (1 + |f*|) <= tau.
```

The corner path takes y=0 and requires G=0. The general path uses the
stock multipliers only as an auxiliary vector, not as a KKT assumption.
Dot products, objective, support and comparisons use exact signed dyadics
with 32-bit limbs and 64-bit carry arithmetic. Exceeding the limb cap
(default 288) rejects rather than rounds. The candidate generation itself
is not trusted. Validation and proof use sparse traversals and bounded-width
arithmetic; the optional forest uses union by size and path compression.
This does not imply a wall-clock advantage.

## Reproduction and limitations

Run here with the original `../../qp.hpp` and a C++20 compiler:

```sh
c++ -std=c++20 -O1 -Wall -Wextra -pedantic smoke.cpp -o /tmp/xqp-cert-smoke
c++ -std=c++20 -O2 -Wall -Wextra -pedantic controls.cpp -o /tmp/xqp-cert-controls
/tmp/xqp-cert-smoke
/tmp/xqp-cert-controls
/tmp/xqp-cert-controls --emit | python3 verify.py
```

The last line is an optional, independent Python standard-library test only.
The C++ experiment has no third-party dependencies. The audit reconstructs
the generated binary64 inputs as rational numbers, checks PSD by exact Schur
complements, verifies planted optimality by KKT or signed ray identities and
checks the feasibility and true normalized loss of each accepted point.

Tested with GCC 14 on the stock header SHA-256
`25eb9717b70bb37da41f28789a74c82f7e93603ec360aedfb973a4724f672404`.
For 16 independent Laplacian pairs, q_j = -2^-30 and |x_j| <= 2^14, stock
returned solved with stationarity 9.31323e-10 and f about -2.77556e-10.
The actual normalized loss was 4.88043e-4. Inspection rejected that point.
The exact prepass returned x_j = 2^14 and f* = -2^-11: pair differences
vanish and every linear term attains its minimum. Smoke checks also cover
forced cap rejection, overflow cancellation, subnormal products, incorrect
rays, a one-ULP threshold, a nonrepresentable endpoint and its inward repair.

The following are **development controls**, not a blind evaluation. After
freezing the candidate, two seeds were drawn (embedded in `controls.cpp`),
24 cases per seed per family, 5 to 11 variables, tau = 1e-7. Results may
depend on stock and compiler. No tuning or timing on these controls.

| Family (48 each) | Exact prepass | Stock accepted | Repaired | Verified rays | Uncertified |
|---|---:|---:|---:|---:|---:|
| Scaled signed PSD trees | 48 | 0 | 0 | 0 | 0 |
| PSD with free null directions | 48 | 0 | 0 | 0 | 0 |
| Wide shifted SPD corners with mixed rows | 48 | 0 | 0 | 0 | 0 |
| Dense SPD interior | 0 | 29 | 0 | 0 | 19 |
| Dense SPD, equality and active one-sided rows | 0 | 0 | 0 | 0 | 48 |
| Non-dyadic singleton endpoints | 0 | 1 | 47 | 0 | 0 |
| Uncovered one-sided SPD | 0 | 0 | 0 | 0 | 48 |
| Inconsistent bounds | 0 | 0 | 0 | 48 | 0 |
| Recession with known feasible point | 0 | 0 | 0 | 48 | 0 |
| Tilted PSD tree cut by a mixed row | 0 | 18 | 0 | 0 | 30 |
| **Total** | **144** | **48** | **47** | **96** | **145** |

The independent audit found no invalid accept in this set. Largest accepted
normalized loss: 2.23518e-8. Of **145 refusals**, 49 exceeded the gap bound,
48 lacked a finite singleton cover, and **all 48 dense mixed cases with an
equality failed exact primal feasibility**. The latter is a major coverage
gap, not evidence of infeasibility: exact planted witnesses exist. The check
does not isolate which row failed. The experiment is not a general cure for
poor scaling or nearly feasible equality solutions.

### Follow-up: offline rational feasibility audit

The optional Python audit tries one exact pivot repair per dense mixed
development case. It retains the original stock binary64 values in all
nonpivot coordinates, solves the equality residual equations exactly, and
rechecks every original bound. It uses the unchanged stock multipliers to
test the support gap at the rational point (with exact singleton bounds)
and checks each computed bound against the planted optimum. This
is a separate witness, **not** a certificate of the rounded stock output.
Neither C++ solver nor its success contract is changed.

```sh
/tmp/xqp-cert-controls --audit-mixed | python3 audit_equalities.py
```

All 48 stock outputs violated an equality under exact arithmetic; 24 also
violated an inequality. After repairing the equality, 26 still violated
an inequality. Of the 22 that satisfied every constraint, 19 passed the
gap test at 1e-7 and three did not. The one-row cases reached denominator
length 57 bits; the largest absolute coordinate change was 2.90e-8.
The repair did not use the planted solution or its duals. These are the
same disclosed cases, not held-out evidence, and there is no timing claim.

The audit also covers the bounded problem minimizing x²/2 subject to
3x=1 and -1<=x<=1. Multiplication of the nearest binary64 x by 3
rounds to 1, but the exact residual is -2^-54. The rational point 1/3
passes the exact checks at zero gap with multiplier -1/9, whereas
no binary64 point is exactly feasible.
