# Frozen paired screen (untimed)

Stock xqp at `1c640b96bd09d67162f51a17e682a5dca01cbbc4`. No alternate
solver. One cold default solve per row using the existing [driver](../audit/driver.cpp)
(including native fallback if reached); only abs_tol = rel_tol changes.
Use both 1e-4 and 1e-7. No retries or data-dependent changes. These six small
analytic originals and their alternate encodings are **development controls**,
not fresh held-out evidence, timings, or independent samples.

* Mixed SPD with a free row, an equality, active one-sided constraints and slack
  intervals; SPD with dependent equalities; and a bounded singular problem
  with multiple minimizers. P is a Gram matrix with identity rows in the SPD
  factors. Plant q from stationarity and verify primal and dual conditions.
* The [public wide-box witness](../experiments/diagonal-shadow/README.md),
  not the rejected solver. Its exact optimum is -1/2048. Injecting x=y=0
  into the scorer must pass residuals yet fail normalized objective (1/2049).
  This synthetic check isn't a solver result. A distinct minimizer of the
  flat case must pass. Nonzero invalid rays must fail.
* Inconsistent three-row equality cycle and feasible unbounded one-sided
  problem with a nontrivial recession cone. Require exact certificates.

## Seven encodings of each original

Represent x=Tz by assigning each new coordinate to one old index with
positive weight t. R selects and scales original rows by r. Send
P'=c TᵀPT, q'=c Tᵀq, A'=RAT, l'=Rl, u'=Ru. Preserve missing endpoints.
Besides identity, scale only variables (base-two exponents -5,4,-2,3)
or only rows (3,-4,2,-2), cycling by original index; separately use only
c=2^12 or only c=2^-12; shuffle only; or combine both scales, the shuffle
and c=2^-12. Shuffle by increasing SHA-256 of ASCII `xqp-1:{tag}:{i}`,
tag = variables or rows, i = original zero-based index.

Reject non-roundtripping transforms, nonexact, subnormal, underflowing or
overflowing finite input coefficients. Recheck transformed witnesses before
execution. Supply binary64 hex text for coefficients; C++ converts to sorted
lower CSR for P, full CSR for A. The driver emits round-trippable binary64.
Map all results back exactly: x=Tz, y=Rᵀy'/c, likewise Rᵀd'/c for primal
infeasibility and Td' for recession. No ray rounding, repair or normalization.

## Decision in original units

Use exact rationals throughout scoring, including the decimal thresholds.
Require correct status. For solved cases use the [audit](../audit/run.py)
componentwise normalization. With a=Ax, w=clip(a+y,l,u), require maxima of

* |a-clip(a,l,u)| and |a-w|, each divided by 1+max(|a|,|w|),
* |Px+q+Aᵀy| divided by 1+max(|Px|,|q|,|Aᵀy|),

to be at most the requested tolerance. Separately require
|f(x)-f*|/(1+|f*|) at most that tolerance. The enclosure [f*,f*] follows
from exact feasible zero-residual KKT and PSD, not a solver estimate.
This is an objective discrepancy at returned x, not a suboptimality bound
for an infeasible x. Never require identical primal vectors.

For primal infeasibility require Aᵀd=0 and strictly negative support sum
using upper endpoints for positive entries, lower for negative; reject
unavailable endpoints. For recession require Pd=0, qᵀd<0 and Ad nonnegative
on finite-lower and nonpositive on finite-upper rows; the known feasible
origin is checked separately. Check rays in both representations.

Report all rows, including limits, with status, residuals, objective and ray
flags separate. Raw-unit KKT and objective checks are diagnostics, not the
original-unit score. Pair by original and tolerance; report both successes,
both failures, losses and gains relative to identity. The screen fails on
any rejected row, even if all encodings agree. Freeze source and exact stdin
digests before execution. No comparisons or solver modifications.
