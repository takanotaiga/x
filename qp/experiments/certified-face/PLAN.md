# Frozen scope: rational active-face rescue

No change to the stock solver or the certified-box API. Call the box experiment
first (tau = 1e-7 by default). Only on an uncertified stock success, attempt a
small coupled solve for primals **and** multipliers on up to four working sets.
Two prime fields and bounded rational reconstruction are proposal mechanisms
only. An accepted additional result must satisfy every KKT identity over the
original binary64 data, as a distinct rational witness, not a double vector.
Do not treat refusal as evidence of infeasibility.

Before measuring new cases, freeze the candidate and generator together, then
draw a new seed. Confirm these controls:

* Original 480 generated controls: preserve the 239 primal and 96 ray results
  on the reference build; rescue at least 40 of 48 dense mixed refusals.
* A new sample of 24 cases per family: coupled dense, banded, redundant,
  semidefinite, non-dyadic and scaled systems; unplanted unconstrained SPD
  controls at small and larger sizes; infeasible and recession controls.
  Evaluate every case. Require at least 75% additional exact recovery among
  refusals **pooled over the first six families** and report each separately.
  Report both unplanted families regardless of result: large-denominator
  rationals are expected to defeat this method.
* Independent Python Fraction audit of every accepted point, ray and rational
  KKT pair. Require zero false accepts. Separate negative, arithmetic, malformed
  witness, size and analytic controls. No retry with a tuned seed, thresholds
  or subset. The new sample is a development check, not a blind production
  benchmark or proof of general superiority.

No timing gate or promotion. This experiment pays for the box attempt and
adds work on refusals; it cannot be a speedup of that same API. The question
is whether a tightly capped recovery can earn broader, truthful coverage.
