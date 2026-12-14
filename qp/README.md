# xqp

An experimental, single-threaded C++20 convex quadratic-program solver. The
implementation in [qp.hpp](qp.hpp) needs only the standard library. No external
solver, BLAS or sparse factorizer is used by xqp.

```sh
cd qp
c++ -std=c++20 -O3 -Wall -Wextra -pedantic check.cpp -o /tmp/xqp-check
/tmp/xqp-check
```

## Interface

Minimize `0.5 x' P x + q' x` subject to `l <= A x <= u`, following the
[OSQP problem and dual conventions](https://osqp.org/docs/solver/). Pass the
**lower triangle of P** and **all of A** in zero-based compressed sparse row
form: row offsets, strictly increasing column indices within each row, values.
The caller must supply a positive semidefinite P; the solver checks the format,
not convexity. Use equal bounds for equalities and ±infinity for absent bounds.
Empty A is allowed. Negative multipliers correspond to lower bounds.

```cpp
#include "qp.hpp"
int main() {
    using namespace xqp;
    Csr P{{0,1,3},{0,0,1},{4,1,2}};      // [4 1; 1 2]
    Csr A{{0,2,3,4},{0,1,0,1},{1,1,1,1}};
    Solver solver(P,A);
    Result s = solver.solve({1,1},{1,0,0},{1,.7,.7});
    if (s.status != Status::solved) return 1;
    // x = (0.3, 0.7), y = (-2.9, 0, 0.2)
    s = solver.solve({1.01,1},{1,0,0},{1,.7,.7}); // same matrices
    return s.status == Status::solved ? 0 : 1;
}
```

## How it works

- Separable quadratics with at most one nonzero per row intersect scaled
  variable bounds, solve scalar quadratics (including linear terms), then
  reconstruct duals. Duplicate and sign-reversed bounds are supported.
- [Revision 7](V7.md) detects paired SPD blocks and projected box systems.
  Its other sparse paths use bounded minimum-degree ordering and, for
  eligible mixed problems, a matrix-free Schur iteration.
- [Revision 8](V8.md) adds a blocked dense factor and caches transformed
  constraint rows across changing working sets. The constructor can now
  take ownership of temporary matrices without copying them twice.
- [Revision 9](V9.md) can eliminate active graph-difference constraints
  and signed boxes by component offsets, then solve a reduced sparse problem
  without factoring the entire saddle matrix.
- [Revision 11](V11.md) tries projected face identification and a
  matrix-free MINRES correction for nonlocal multi-term rows with coupled
  or zero Hessian. The full original KKT check remains mandatory.
- [Revision 12](V12.md) handles crowded working sets and can apply
  predictor/corrector steps with a pentadiagonal factor and one border
  for narrow finite-interval problems.
- [Revision 13](V13.md) can eliminate signed active singleton bounds
  before factoring a smaller dense subproblem. It checks every original
  row and reconstructs each pinned multiplier with its original sign.
- [Revision 14](V14.md) can reuse the last verified primal/dual estimates
  for small changes in q and the bounds on selected sparse, graph and
  dense paths. `Result::predicted` signals use, not success without
  fallback. Every solve checks the current problem.
- [Revision 15](V15.md) offers an optional continuation after sparse
  interval barrier solves. Set `Options::project_updates` to true to
  try signed face corrections on a nearby update. It is off by default.
- [Revision 16](V16.md) can eliminate interval multipliers before a
  bounded accelerated cold solve. Set `Options::accelerate_cold` to true
  to try it on the first solve. The default is off.
- General QPs use simultaneous working-set updates. A proximal regularization
  on both blocks of the saddle system permits dependent constraints; the
  residual is checked against the original, unregularized problem. The LDLᵀ
  factor is cached across calls if the same constraints stay active.
- In the skyline factorization each active multiplier follows the last
  variable it touches. Stencil constraints and banded Hessians therefore use
  O(Nw) storage and O(Nw²) factor work for system dimension N and maximum
  profile width w. The optional ordering is heuristic: poorly
  ordered graphs can degenerate to dense storage and cubic work.
- For wide, sparse systems, a [structural LDLᵀ path](V6.md) uses elimination
  tree reach to avoid storing a mostly empty skyline.
- On challenging inputs, a [scaled predictor/corrector](V5.md) with
  [structural work limits](V6.md) eliminates inequality slacks and reuses
  each factor for two solves. It is attempted first for very tall inputs,
  otherwise after working-set stalls. An ADMM fallback uses the full
  constraint set. Native results count working-set, interior-point and
  ADMM steps plus numerical factorizations, projected sweeps and Krylov steps.

## Reading results

`solved` requires finite values and small infinity norms of stationarity and
`Ax - clamp(Ax + y, l, u)` checked componentwise. Both tolerances default to
1e-7; relative slack is capped at the absolute tolerance plus 16 units of
machine epsilon times local scale, to avoid masking a residual in a small
row with a much larger, unrelated coefficient. These are numerical tests, not an exact optimality proof.
`primal_infeasible` returns a separating multiplier; `dual_infeasible` returns
a descent direction in the Hessian nullspace (unbounded objective **if**
primal feasibility is known). Ray verification uses FMA and TwoSum expansions rather than a
rounded dot product; overflow or possible product underflow is treated as
inconclusive. An integer candidate can recover rays not representable after
normalization. A [bounded graph-cycle check](V10.md) also tests signed
difference constraints for exact separating multipliers. Large-coefficient solutions also get a stricter KKT recheck.
Use IEEE binary64 round-to-nearest, gradual underflow and **no fast-math**.
Inconclusive results may hit the iteration limit. Verify results independently
for sensitive applications. `limit`, `numerical` and
`profile_limit` are **not** proofs of either infeasibility or optimality.
Bad inputs throw `std::invalid_argument`.

The default profile budget is 24 Mi numerical factor entries; it is not
a total memory cap (symbolic indices and work buffers are additional). Ill scaling, degeneracy and
arbitrary sparsity can defeat the current method. Tests cover analytic
examples, changed bounds, forced fallback, certificates, dependent rows
and 49 constructed problems with known solutions. They are not evidence
of a speed advantage over established solvers.

See the [first synthetic benchmark](BENCHMARK.md) for native timings,
independent quality gates, raw-run reproduction commands and observed losses.

The [public Maros–Mészáros comparison](PUBLIC.md) includes all unsuccessful
cases as well as a separate OSQP termination-interval sweep.

The [v5 solver report](V5.md) and [v6 sparse factor report](V6.md)
record development-set results and remaining losses. These public problems
were used during development.

[Revision 7](V7.md) measures permuted sparse systems, including a large
but decomposable case. The numeric gains on these planted benchmarks do
not establish general superiority over existing solvers.

[Revision 8](V8.md) compares denser Hessians and constraints against
the sparse **and** dense PIQP and ProxQP baselines, and four OSQP
termination settings.

[Revision 9](V9.md) stress-tests permuted sparse systems up to 4,096
variables and 24,576 constraints. It separates verified paired timings
from timeouts and includes all-size rational checks.

[Revision 10](V10.md) checks signed infeasibility certificates on cycles
up to 65,537 variables, retaining all inconclusive results. It is a
correctness change, not a new speed comparison.

[Revision 11](V11.md) tests nonlocal sparse quadratics and LPs against
six solver configurations. Each constructed problem has an exact KKT
witness and a separate feasible point. Unpaired timings are not speedups.

[Revision 12](V12.md) samples objectives independently of solutions and
bounds the unknown optimum using an interior point and a curvature proof.
It separates external controls, tighter stopping tests and path ablations.

[Revision 13](V13.md) checks signed and missing endpoints, dense
factor models, full Gram matrices and loose-box controls. It reports
when the new route succeeds, falls back or is bypassed.

[Revision 14](V14.md) tests consecutive objective and bound changes with
a new active set at every step. It separates setup, first solve, individual
updates and entire sequences, including regressions and failed controls.


[Revision 15](V15.md) measures the optional correction on new coupled
interval sequences, including failed attempts, unchanged default output
and whole-sequence wall times. Cold solves often lose to external controls.

[Revision 16](V16.md) compares cold solves from the same unconverted
inputs, including genuinely singular dense quadratics. It separates
the new route's gains, bypasses and losses to stronger external controls.

The [Autoware-shaped lateral MPC replay](lateral/README.md) measures 120
supplementary synthetic QPs with fixed or changing Hessians, including
conversion and setup. Stock xqp wins five of six fully verified median
comparisons; dense ProxQP wins the changing sweep with API reuse.
This is an offline application-shaped comparison, not a stock controller run.
The [native follow-up](lateral/native/README.md) adds HPIPM and a separate
comparison that charges condensing or stage packing. Stock beats eligible
OSQP medians in all 18 cells but beats the best eligible external median
in only six, all for the fixed-Hessian arc.

An [opt-in network solver](experiments/network/README.md) handles changing
weighted edges and sparse rows with up to eight entries. On six synthetic
24- and 80-variable sequences, its checked reuse medians beat the best
verified native control by 2.49–10.14×. The solver requires a known
interior witness and a strongly convex Hessian; it does not replace stock.

A separate [cold robustness screen](experiments/quotient/README.md)
ties stock on 64 primary cases and verifies 14/16 extreme-scale cases
versus 0/16 for stock. It still refuses every hidden-equality and
asymmetric long-chain case. No speed or production claim is made.

A [graph initializer](experiments/graph-start/README.md) recovers 16/16
of those asymmetric chains and verifies 36/36 new chain and tree cases.
It requires supported difference rows, a second solve and, in 43 of
those 52 cases, normalized stock fallback. No latency was measured.

A [public coverage audit](experiments/public-coverage/README.md) checks
all 138 Maros–Mészáros input sizes. None of the 26 small problems meets
the Graph-start format. Stock passes the four numerical checks on all
26, but only 7 pass a stricter exact-feasibility and objective audit.
Across all tested outputs, 14 of 26 have a strict pass. No speed claim.

A subsequent [wide rational recovery](experiments/wide-face/README.md)
certifies exact KKT pairs for 21/26 of the same public problems, including
seven previously unresolved. It calls stock first, then pays for modular
elimination and exact verification. No production or speed claim.

A [rejected diagonal-shadow experiment](experiments/diagonal-shadow/README.md)
failed the two-size speed screen in all six nonseparable families. A separate
bounded singular example passed its numerical residual checks but failed
the objective audit. The production solver is unchanged.

An [untimed original-unit gate](representation/README.md) tests whether
scaling and ordering change the verified outcome of six analytic problems.
On the bounded singular case, stock reports solved even in the original
encoding despite missing the known objective. This is separate from the
rejected prototype and no solver behavior changed.

An [opt-in objective certificate experiment](experiments/certified-box/README.md)
rejects that incorrect stock point and certifies an exact optimum for the
wide-box example. It is not the default solver: coverage has substantial
limits, including dense mixed problems, and no speed comparison was made.

A separate [rational active-face experiment](experiments/certified-face/README.md)
recovers exact primal-dual pairs on all 48 of those dense mixed cases and
143 of 144 new planted mixed problems. It declined all 24 larger unplanted
unconstrained cases. This adds verification work and is not a speed result.

A [curvature certificate](experiments/certified-curvature/README.md) covers
those 24 larger unconstrained SPD cases at bounded objective loss but not
the mixed equalities. The timing measures verification reuse only.

See [Maros–Mészáros](holdout/RESULTS-v7.md), [ordered OQP](oqp/RESULTS-v8.md)
and [QPLIB](fresh/RESULTS-v9.md) for independent public comparisons,
including [the v13 repeat](fresh/RESULTS-v13.md) with unchanged QPLIB
coverage. [The evidence map](EVIDENCE-MAP.md) separates failure modes.

[The v14 OQP repeat](oqp/RESULTS-v14.md) preserves the original sequences and controls.
