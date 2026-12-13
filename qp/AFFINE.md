# Lossless affine-equality presolve: correctness prototype

**Untimed, opt-in, cold solve only.** [Source](affine.hpp) ·
[Native tests](affine_check.cpp) · [Frozen proposed gate](AFFINE_PROTOCOL.md).
No change to `qp.hpp`, no performance run and no public test inputs.
This is not a claim that equality-heavy problems represent general QPs.
Substitution and reconstruction have substantial prior art including
[GALAHAD PRESOLVE](https://ralna.github.io/galahad_docs/html/C/presolve.html).

```cpp
#include "affine.hpp"
xqp::affine::Report report;
auto answer = xqp::affine::solve(P, A, q, lower, upper, {}, &report);
```

Same lower-triangle P, full A, sorted CSR and PSD input contract as v16.
The convenience wrapper is separate from the reusable Solver API. It does
not infer inequality labels, estimate fixed coordinates or assume a
particular reduced solver. Its only substitutions are consequences of
**finite exact equalities**. A general mixed row need not be eligible to
remain in the QP.

## Structural reduction

1. Consider singleton and two-entry equality rows with signed power-of-two
   coefficients of magnitude 2⁻¹² through 2¹². Attach singleton rows to an
   extra vertex fixed at zero. Traverse that component first and every
   remaining component independently. Keep a spanning forest.
2. Each selected edge a xᵢ + b xⱼ = t gives
   cⱼ = (t − a cᵢ)/b and dⱼ = −a dᵢ/b. A free root starts with (0,1),
   the fixed vertex with (0,0). Write x=c+Tz, with T having at most one
   signed power of two per row (dᵢ in its component column).
3. Transform **all** other rows, including non-tree edges, to
   l−Ac ≤ ATz ≤ u−Ac. A cycle need not be redundant: it can uniquely fix a
   remaining root. Only a consistent row with exactly zero coefficients
   can be discarded. An inconsistent zero row proposes a separating
   multiplier, subject to the full original Farkas check.
4. Assemble TᵀPT, Tᵀ(Pc+q) from the original lower triangle. An
   off-diagonal entry whose endpoints merge into one root contributes
   twice to the new diagonal. The crossed terms from anchored coordinates
   still enter the linear objective. A constant objective shift is immaterial
   to the optimizer; evaluate reported objectives on the original problem.
   Use the ordinary v16 Solver, no recursion, with inner absolute tolerance
   min(requested abs_tol, 10⁻⁶)/4 and relative tolerance zero to leave a
   margin for lifting. If all coordinates are fixed no Solver is needed.

For a solved candidate, restore x and put the retained y values back at
their original row indices, giving discarded redundant rows zero multiplier.
Starting with r=Px+q+A_keptᵀy, walk tree edges in reverse discovery order.
On child j set y_edge=−rⱼ/b, then add a y_edge to the parent's residual.
For Farkas certificates use the same procedure starting with A_keptᵀy
alone. A recession direction lifts as T d, **without c**.

## Why an unverified reduced result is not enough

- All transformations use private buffers. Require finite input vectors
  except valid infinite endpoints. Products must have zero FMA remainder,
  sums zero TwoSum tail, divisions pass an exact round trip, and inspected
  nonzero data and transformed scalars must stay within 2⁻³⁰⁰ to 2³⁰⁰.
  Even a low bit that might cancel later causes refusal. Restrict cumulative
  nonzero dᵢ to the same ±12 exponent range as edge coefficients, and
  forest depth to 32. IEEE binary64 round-to-nearest, gradual underflow
  and no fast-math are required. Expansion arithmetic rejects unsafe
  underflow and intermediate overflow rather than assuming zero.
- Reduced coordinates and recovered multipliers **are numerical**. A lifted
  point is accepted only after expansion-based comparisons in original
  coordinates to min(requested abs_tol, 10⁻⁶): primal bounds, stationarity,
  projection residual, missing endpoint signs, and signed complementarity.
  Narrow coefficient rows get an additional scale-sensitive primal
  test. This is not an exact optimizer or forward-error guarantee.
- Farkas requires exactly Aᵀv=0 and strictly negative finite signed
  endpoint cost. Recession requires exactly Pd=0, qᵀd<0 and the right
  sign for every finite bound on Ad. No tolerance is applied to either.
  A recession ray by itself is a dual-infeasibility witness, not a proof
  of primal feasibility.
- `bypass` means insufficient eligible inputs or unsupported size/mode.
  `refused` means an attempted exact transformation was not admitted.
  Both defer to v16's ordinary solution semantics. `fallback` means
  reduced computation or postsolve was inconclusive: destroy private state
  and restart on the unmodified original. A fallback solved result is
  also checked against the strict lifted-point tests; failure demotes it
  to numerical. All returned rays, even base-solver rays, are rechecked.
  No failed candidate or stale certificate may be accepted as a witness.
  Other routes are `reduced`, `fixed`, `farkas` and `recession`.
- Limit admission to n≤8,192, m≤65,536, ≤1,000,000 stored entries per
  matrix and at least n/4 removed coordinates. Preserve the base profile
  limit. Two stable counting passes per matrix give O(n+m+nnz) structural
  work and extra storage, excluding the downstream solver and expansion
  costs. One destination per input entry limits matrix nnz, **not** fill:
  quotient hubs can still produce quadratic factor storage and cubic work.
  Non-dyadic coefficients and long, ill-scaled chains can refuse a trial;
  even a successful contraction may not repay the extra copies and checks.

## Untimed native verification

Both commands passed on the v16 header with GCC 14.2, single logical CPU.
The standalone tests check 40 generated dyadic known solutions with signed
edge scales, non-tree constraints that fix a root, independently anchored
and unanchored components, all-fixed problems, a mixed unsupported ratio,
five Farkas and two recession witnesses, weakly inconsistent cycles, lost
bits in products and additions, depth/exponent limits, nonfinite data,
forged cancellation witnesses, missing sign and complementarity failures,
and a reconstructed multiplier too large to represent a unit correction.
No tiny-gate cases have been run here.

```sh
taskset -c 7 g++ -std=c++20 -O2 -Wall -Wextra -Werror -pedantic affine_check.cpp -o /tmp/affine-check
taskset -c 7 /tmp/affine-check
taskset -c 7 g++ -std=c++20 -O1 -Wall -Wextra -Werror -pedantic -fno-omit-frame-pointer -fno-sanitize-recover=all -fsanitize=address,undefined affine_check.cpp -o /tmp/affine-san
ASAN_OPTIONS=detect_leaks=0 taskset -c 7 /tmp/affine-san
```
