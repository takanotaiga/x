# Maros–Mészáros small-problem admission and correctness audit

Public **development** corpus, already used by earlier stock versions.
No blind claim, timing, rankings or tuning. Freeze this plan before
opening any MAT data; the published size table and historical report
are known. Freeze code and input inventory before new solver calls.

* Account for all 138 problems in the [pinned sources](../../PUBLIC.md)
  without redistributing the matrices. Use the MAT archive binary64
  coefficients and objective constant, not an idealized decimal
  reconstruction. Match all names with the pinned table (drop MAT
  underscores); the table value is rounded solver output only. For
  every file record the MAT digest and dimension. As in public.py,
  treat lower values below −9e19 and upper values above 9e19 as missing,
  drop only fully free rows, sort sparse columns, sum duplicates and
  remove exact zeros. Check symmetry, dimensions, endpoints and finite
  coefficients. Keep unmodified row units; no presolve or artificial
  bounds. A changed/missing file blocks a complete result.
* All n ≤ 96 and retained m ≤ 2048 enter the small cohort, including
  one-sided, unbounded, dense, dependent and equality rows. Require
  exact PSD of the binary64 Hessian via rational Schur elimination
  before calling any method. A zero pivot requires a zero trailing row.
  Keep excluded models in the counts. QPLIB is not added: the minimum
  n in [its eligible inventory](../../fresh/PLAN.md) already exceeds 96.
* Call fresh stock and certified-box on all small PSD cases (the latter
  is also the first stage of certified-face). Use certified-face rescue
  only at n ≤ 64 and m ≤ 192, certified-curvature at n ≤ 64. Require
  lower-triangular P and full A in sorted CSR. Use stock defaults and
  certificate tau=1e−7. Score the original candidate, never a Python
  polishing step. Distinguish method out-of-scope, refusal and audit
  failure. Recession or separation outputs do not count as solutions.
* Graph-start includes unmodified Quotient first, then its conditional
  witness retry and Network or reduced-stock routes. Admit only n ≤ m
  ≤ 288; each row 1–8 entries; finite bounds throughout; one nonfixed
  +1 singleton per variable, stably moved to the front; only two-term
  equalities. The solver itself must still check scaled curvature, exact
  relation type, witness and all further restrictions. Restore the raw
  row order before independent checks. List all failed format gates, not
  just the first. No independent Network call with a supplied center.
* Compare no latencies: the proposal contracts, cost and setup differ.
  Use a fresh process per problem with a 30 s safety timeout, one CPU
  and 4 GiB address-space cap for non-sanitized runs. Record failures,
  no replacement, no larger budgets after observing results.

## Common strict success gate

Audit **all** proposed solutions using exact fractions reconstructed
from the original binary64 inputs and outputs or the explicit rational
face witness. Reject nonfinite values and nonzero multipliers aimed at
missing endpoints. Signed multipliers are positive for upper bounds.
For primal-only checks use the available auxiliary y (zero for an exact
corner). A returned certificate is recorded separately from the stricter
common pass. Require:

1. **Exact** primal feasibility including every equality, stricter than
   the Graph-start and stock numerical thresholds. Separately report
   the four residual tests at 1e−6 even when exact feasibility fails:
   absolute primal and projected normal, absolute signed complementarity
   divided by 1+|y_i|, componentwise stationarity divided by
   1+max(|(Px)_j|,|q_j|,|(Aᵀy)_j|).
2. For f including the constant, g = Px+q+Aᵀy and signed endpoint b,
   form a certified lower bound L = f(x) + yᵀ(Ax−b) − correction.
   Use the smallest available correction from (a) the support
   max_{z in singleton box} gᵀ(x−z), allowing missing bounds when
   their coefficient vanishes or points to the other side, and (b)
   gᵀw/2 if Pw=g, solved exactly by the PSD elimination. The latter
   follows by completing the square. For a feasible x, U=f(x).
   Require 0 ≤ U−L ≤ 1e−6 (1+max(0,L,−U)); also report exact KKT
   identities and agreement within 1e−6 (1+|reference|) with the
   published value as a diagnostic, not as an optimum proof.
3. Rational-face rescues must satisfy exact KKT. No inferred success
   from a small objective error, a stock solved flag or a refusal.
   Keep per-case failures; any post hoc repair is a separate development
   experiment and may not overwrite these results.
