# Bounded wide-face reconstruction

Use the entire [public small cohort](../public-coverage/README.md) as
**disclosed development data**, including all 12 unresolved strict cases.
Stock results and previous gates are known. No changes to stock,
certified-face or the earlier audit. No timing or deployment claim.

* For each cold input call stock defaults once. If solved, use its x,y
  only to choose up to four distinct signed working sets by the unchanged
  Face rules. On each set solve modular systems for the determinant and
  Cramer numerators after exact row-wise power-of-two scaling. Try ≤216
  descending 30-bit primes and refuse a face after three singular images.
  Refuse active count > n, n > 96 or m > 2048. Permit only finite CSR
  coefficients with the existing xqp convention. The caller must first
  prove PSD. No approximate witness on failure.
* Accept only after the C++ original-data checker proves all feasibility,
  signed endpoint equalities and stationarity **exactly** using the common
  denominator. Externally check the original MAT or generated binary64
  data with the independent public-coverage rational Schur PSD and KKT
  auditor. An incorrect accept invalidates the experiment. Require the
  objective including any constant, not the rounded table, to have a
  zero-width optimum enclosure. Never write raw vectors to the repository.
* Revisit all 24 large-denominator unconstrained failures from
  certified-face at its disclosed seed 0x178a240e805f96dd. Separately,
  freeze source and draw one fresh public seed before any validation
  measurement. Generate 16 each: dense SPD, full-row-rank equalities,
  mixed boxes and sparse one-sided rows. Each combines four sizes from
  12 to 48 with four draws. Generate the objective independently of
  constraints, no planted primal or dual solution. Add eight exactly
  redundant-equality systems; their singular working sets must refuse.
  Never change the seed or remove a nonsuccess.
* Smoke checks: row swaps, an unlucky prime, repeated prime failures,
  cap exhaustion, dependent rows, wrong faces, missing endpoints,
  perturbed witness and non-solution controls. Independent archive
  validation includes the development cases, the prior 24 refusals
  and all 56 new inputs. For each problem use a separate process,
  one CPU, 4 GiB address-space cap and 30 second watchdog; failures
  remain in the denominator. Suppress the address-space cap only in
  separate ASan/UBSan checks.
* Continue as a correctness candidate only if ≥2 of the 12 unresolved
  public cases, all 24 prior refusals, ≥15/16 dense and ≥15/16 equality
  validation cases, and ≥8/16 mixed cases have exact certificates,
  with no bad accepts or dependent-case certificates. Report every
  count, cap and fallback; nothing here establishes speed.
