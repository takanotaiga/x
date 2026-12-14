# Wide rational recovery on a predicted active face

This opt-in C++20 experiment recovered **21 exact KKT pairs on 26 small
public QPs**. Seven had no strict pass in the [earlier audit](../public-coverage/README.md).
All 26 already passed stock's four numerical checks. The advance is
in provable accuracy and coverage, **not speed**. The public instances
are known development cases; 112 larger problems remain out of scope.

[Plan](PLAN.md) · [Implementation](wide.hpp) · [Frozen sources](frozen.sha256)
· [Independent checks](validate.py) · [Per-case results](result.json)

## Evidence

An exact pass requires the independent verifier to prove the binary64
Hessian PSD, every original row feasible, signed complementary slackness
and stationarity with zero error. Each accepted point has a zero-width
objective enclosure with the original offset. No table value goes to the
solver. No approximate solution, timeout, skipped problem or refusal
counts as an exact pass.

| Development or validation set | Exact KKT | Modular systems tried | Largest reduced common denominator (bits) |
|---|---:|---:|---:|
| Public, prior strict pass | 14/14 | 56 | 66 |
| Public, prior unresolved | 7/12 | 860 | 657 |
| Prior large-denominator free problems | 24/24 | 96 | 99 |
| Fresh dense SPD | 16/16 | 456 | 1,054 |
| Fresh full-rank equalities | 16/16 | 476 | 890 |
| Fresh mixed rows | 15/16 | 490 | 406 |
| Fresh redundant equalities, intended refusals | 0/8 | 24 | — |

**Newly certified public inputs:** DUAL1, DUAL2, DUAL4, DUALC1, DUALC2,
DUALC5 and LOTSCHD. DUAL2 needed 193 modular systems; its unreduced
denominator had 4,720 bits. LOTSCHD's reduced common denominator had 657
bits. The [earlier Face](../certified-face/README.md) could not recover
LOTSCHD, and the other six exceed its size limits. The result therefore
does not isolate wider arithmetic from increased dimension limits.

**Five still unresolved.** DUALC8, QAFIRO and QSHARE2B hit oversized
working sets or repeated singular images. KSIP's two in-budget systems
produced invalid KKT pairs after a first oversized proposal. QPCBLEND
exhausted 216 primes on its last proposal. The mixed validation miss
had an oversized set, a singular-image refusal and a wrong face. All
eight dependent controls were feasible but the proposed KKT systems
were singular. A refusal is not an infeasibility diagnosis.

The fresh inputs use one seed drawn after source freeze. Each of the
three primary families combines four draws at n = 12, 24, 36 and 48.
No solution is planted. The Hessian is an integer Gram matrix divided by
65536 plus nI, with an independently drawn linear term. Equality rows
have distinct leading pivots and four additional coefficients. Mixed
problems use finite boxes and three-term one-sided inequalities. The
eight controls duplicate a scaled equality. The prior 24 are the exact
same inputs on which Face did not recover rational solutions, not new
held-out tests.

Across 106 cases, stock returned solved 106 times. Recovery attempted
136 distinct working sets (counted within each problem), 2,458 modular
linear systems and 449 original KKT checks before 92 exact returns.
Twenty-seven working sets were oversized, 13 hit repeated singular
images, three failed exact verification at the full reconstruction
bound, and one reached the prime cap. No timeout or arithmetic overflow
occurred. The published [screen](PLAN.md) passed. No changes were made
to stock, the older experiments or their success criteria.

## Interface and proof

```cpp
#include "wide.hpp"
namespace w = xqp::wide;
// Caller establishes that the original binary64 P is PSD.
auto result = w::solve(w::AssumePSD{}, p, a, q, l, u);
if (result.witness) {
    bool valid = w::verify(w::AssumePSD{}, p, a, q, l, u, *result.witness);
    // Coordinates are signed integers divided by witness.denominator.
}
```

As in xqp, use lower-triangle P and full A in sorted, unique CSR.
An Integer stores a sign and little-endian base-2³² magnitude. Zero
has no limbs. The positive common denominator is not necessarily
reduced. Use the exact coordinates, not their floating-point conversions.
The PSD tag is a **precondition**, not a convexity test. Invalid input
can throw. Use ordinary IEEE binary64 with gradual underflow and no
fast math.

1. Run stock with default settings. From a solved finite point, try up
   to four distinct signed working sets using the unchanged Face rules.
   Non-success returns no witness. Reject n > 96, m > 2048 or more
   active constraints than variables. No external factorizer is linked.
2. Order columns as active multipliers then primal coordinates. The
   block matrix is [A_Wᵀ P; 0 A_W] with right side [−q; b_W]. Scale
   each entire row, including its right side, by an exact power of two
   so all entries are integers. Reduce the binary significands and
   exponent shifts directly, without floating-point rounding.
3. For each of at most 216 distinct 30-bit primes, use modular Gaussian
   elimination with row exchanges. Keep the determinant d including
   swap signs and d times the modular solution. By Cramer's rule these
   are residues of fixed integer determinants. Skip singular images;
   three such misses end that face even if the real system is invertible.
4. Incremental Chinese remainder reconstruction centers each residue
   modulo the accumulated product. Try the exact verifier at powers of
   two in the number of usable primes, at the reconstruction bound and
   on the last allowed nonsingular image if the budget is reached.
   If the absolute sum of row i including its right side is below
   2^b_i, Hadamard bounds all determinants by 2^(sum b_i). Once the
   modulus exceeds twice this, further primes cannot help that face.
   The arithmetic cap may refuse before that point.
5. Acceptance never relies on a prime, stock tolerance or determinant
   size estimate. With positive common denominator D and integer
   numerators X and Y, the independent C++ gate requires
   lD ≤ AX ≤ uD, (AX)_i = b_i D where Y_i is nonzero (endpoint by sign),
   and PX + Dq + AᵀY = 0. A missing signed endpoint fails. The original
   dyadic checker has a 288-limb cap; exhaustion refuses, never rounds.
   A separate Python fraction audit repeats the original KKT tests.

The determinant stage is dense, at worst cubic work per prime in the
working-system size. It can be much more expensive than the initial
solve. [Smoke tests](smoke.cpp) include perturbed witnesses, an unlucky
prime, an invertible case blocked by three primes, dependent and bad
faces, missing endpoints, a 5,401-bit determinant and forced exhaustion.

## Reproduce

From this directory, Linux, GCC 14.2, Python 3.12.16, NumPy 2.3.5 and
SciPy 1.17.0. The [public coverage audit](../public-coverage/README.md)
documents the pinned Maros–Mészáros archive and objective table; reuse
those two downloads if available. Only local response files contain
solution vectors. Normal runs use one CPU and a fresh driver process
per problem with a 4 GiB address-space cap and 30 s watchdog.

```sh
set -eu
sha256sum -c frozen.sha256
(cd ../public-coverage && sha256sum -c frozen.sha256)
export OPENBLAS_NUM_THREADS=1 OMP_NUM_THREADS=1 MKL_NUM_THREADS=1
work=$(mktemp -d)
rev=afa738d9a66aca7f5ae223034c72f2e9c6866aff
curl -fsSL "https://codeload.github.com/qpsolvers/maros_meszaros_qpbenchmark/zip/$rev" -o "$work/mm.zip"
curl -fsSL https://raw.githubusercontent.com/YimingYAN/QP-Test-Problems/master/QPS_Files/00README.QP -o "$work/00README.QP"
sh build.sh "$work/bin"
cpu=$(python3 -c 'import os; print(min(os.sched_getaffinity(0)))')
seed=0xd8263400193c01d
taskset -c "$cpu" python3 -B validate.py "$work" "$work/logs" --exe "$work/bin/drive" --seed "$seed"
taskset -c "$cpu" python3 -B validate.py "$work" "$work/logs" --seed "$seed"
```

An additional -O0 ASan+UBSan build with leak detection disabled and
no address-space cap matched all 106 driver responses byte for byte.
The first validation compares a fresh run to the committed counts and
per-case metadata. The second rechecks the stored private responses.
Pass `--out "$work/other.json"` to write a distinct report instead of
requiring identical results on another toolchain.
