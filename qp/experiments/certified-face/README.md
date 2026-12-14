# Exact rational recovery on a predicted active face

**Opt-in experiment, not a default or a speed improvement.** The earlier
[box certificate](../certified-box/README.md) needs finite singleton cover
and exact primal feasibility for a binary64 output. Its offline equality-only
repair certified 19 of 48 dense mixed examples. Here the C++ solver recovers
**48/48** as rational primal-dual pairs by solving for the active
inequalities and equality rows together. It also declines all 24 larger
unplanted unconstrained examples in the new sample.

## Contract

Use the original xqp CSR inputs, lower-triangular P, no fast math, IEEE
round-to-nearest with gradual underflow. **The caller must establish P is
PSD.** The tag acknowledges this; it does not detect nonconvexity.

```cpp
#include "face.hpp"
auto r = xqp::face::solve(xqp::face::AssumePSD{}, p, a, q, l, u, 1e-7);
if (r.rescue) {
    // Exactly optimal rational x and signed KKT y for the original input.
    bool certified = xqp::face::verify({}, p, a, q, l, u, *r.rescue);
    // Every Scalar means numerator * 2^exponent / denominator, not a double.
} else {
    // Inspect r.base.decision. It may still be uncertified.
}
```

The original box attempt is always charged and its outcome retained. Its
accepted primals (possibly tolerance-bounded) and verified rays bypass
recovery. Recession still requires separate feasibility to conclude
unboundedness. If the box test refused a finite stock success, the new path
can supply an **additional** exact witness. A returned rational does not
make a rounded point or the raw stock diagnostics reliable. For example,
3x=1 can never hold exactly at a binary64 x. Refusal is inconclusive, not a
claim of infeasibility. Invalid problem data can throw as in the box API.

## Method

1. Include all equalities. Try the finite endpoints indicated by nonzero
   stock multipliers, then only such endpoints near the stock primal,
   then nearest tight bounds regardless of dual, then just equalities.
   Near means distance at most `1e-6*(1+abs(A_i x))`; ignore duplicated
   proposals. This tolerance does not enter the proof.
2. For proposed rows W and endpoints b, solve
   `[P A_W'; A_W 0] [x; y_W] = [-q; b]` twice by modular elimination.
   A finite binary64 coefficient is an integer significand times a power
   of two; both odd primes admit exact reduction even for negative powers.
   Free coordinates are provisionally zero. Use CRT and extended Euclid
   to reconstruct small signed fractions, also trying a power-of-two
   scaling based on stock exponents. Other multipliers are zero.
3. The modular result **never** authorizes acceptance. Clear the proposed
   fractions' common positive denominator, then use exact signed dyadic
   arithmetic to check all original rows, stationarity `Px + q + A'y = 0`,
   and `y_i > 0 => A_i x = u_i`, `y_i < 0 => A_i x = l_i`. Thus, for
   feasible z, convexity gives
   `f(z)-f(x) >= (Px+q)'(z-x) = y'(Ax-Az) >= 0`. No bounding box or
   stationarity tolerance is needed for this certificate.

Bounds apply **only to the recovery stage**, not to the prior stock and box
work: n <= 64 variables, m <= 192 rows, four distinct faces at most, dense
cubic work and quadratic storage per KKT system of size at most n+m. The
primes are 1000000007 and 1000000009. Numerator magnitude and denominator
are each capped at 2^29, the explicit binary exponent is in [-1074,1023],
and the common denominator must fit in 53 bits. The proof reuses the box
gate's 288-limb cap. Bad primes, dependent rows, wrong faces, representations
outside these caps and insufficient stock accuracy can all cost coverage.
The method adds work on refusals; no speed comparison was performed.

## Results

[Plan](PLAN.md) and [source hashes](frozen.sha256) were fixed before
drawing the new seed. These are generated development cases, not production
or blind data. Use the Python standard library only for the independent
oracle; all solver and certificate code is C++20 without external libraries.

**Original 480 cases** at tau=1e-7: the base outputs match the prior run
(239 primal certificates, 96 verified rays, 145 refusals). Recovery supplied
115 additional exact KKT pairs: 48/48 dense mixed, 19/19 dense interior
refusals and 48/48 uncovered one-sided cases. All 30 refused tilted tree
cuts remained unresolved. Total: 354 primals, 96 rays, 30 refusals.
157 distinct working-set attempts were made, counted per case.

**New 240 cases**: 24 per family. The first six use 8–18 variables, multiple
equalities and active one-sided bounds, and planted KKT points with simple
rational coordinates. No finite singleton box is given. The two
unconstrained SPD families instead draw q independently and solve the
reference system by exact rational elimination. This distinction matters:
the larger problems have genuinely large fractions.

| Family | Exact pairs added | Rays preserved | Refused |
|---|---:|---:|---:|
| Dense coupled | 24 | 0 | 0 |
| Banded | 23 | 0 | 1 |
| Redundant scaled rows | 24 | 0 | 0 |
| Singular PSD | 24 | 0 | 0 |
| Odd coordinate and row factors | 24 | 0 | 0 |
| Power-of-two scaling | 24 | 0 | 0 |
| Unplanted SPD (n=2–5) | 24 | 0 | 0 |
| Unplanted SPD (n=14–20) | 0 | 0 | 24 |
| Contradictory rows | 0 | 24 | 0 |
| Recession with known feasible point | 0 | 24 | 0 |
| **Total** | **167** | **48** | **25** |

All 192 finite new cases were base refusals; recovery took 229 working-set
attempts. The first six families meet the 75% pooled screen (143/144).
For the 24 larger unplanted systems, even the smallest odd part of a
reduced reference coordinate denominator needed 58 bits. The witness
format cannot express their unique optima. No invalid accept was found:
the Fraction auditor checks PSD, reference KKT or ray identities, every
accepted point's true objective and feasibility, and both sides of every
new KKT witness. Only original data and tau reach the C++ test bridge.

## Reproduce

From this directory, using GCC 14.2 and Python 3.12 as the reference:

```sh
set -eu
sha256sum -c frozen.sha256
out=$(mktemp -d)
for name in smoke drive ../certified-box/controls; do
    c++ -std=c++20 -O2 -Wall -Wextra -Werror -pedantic "$name.cpp" -o "$out/$(basename "$name")"
done
"$out/smoke"
"$out/controls" --emit > "$out/old"
python3 ../certified-box/verify.py < "$out/old"
python3 audit.py "$out/drive" --old "$out/old"
python3 audit.py "$out/drive" --seed 0x178a240e805f96dd
```

The old-case gate includes the reference build's expected counts and
checks all emitted prior decisions, reasons and applicable outputs. Changes
in stock arithmetic, compiler or generator may change counts. The smoke
test covers bad multipliers, invalid witnesses, subnormal and large numbers,
3x=1, the size cutoff and the previously reported nearly flat pair example.
