# Witness-free robustness screen (before implementation)

Quality only: no timing, no change to stock or the frozen Network code.
Test a narrow mitigation, not general Phase I or an infeasibility oracle.

* Generate cold N=12 and 24 problems, 8 per family per size, changing
  support between calls. Each new instance has compact rows and finite
  boxes. Draw one public seed after source freeze. No planted optimizer,
  no initial iterate or interior point passed to the algorithms.
* Families: ordinary; badly scaled columns and rows; mixed-scale affine
  difference equalities with dependent cycles and duplicates; the same
  with intrinsic near-singularity; extreme scale stress. Keep the extreme
  cases separate. Include an additional no-strict-interior family where
  two inequalities force a hidden equality, plus standalone invalid
  curvature, inconsistent and unsupported controls. No private data.
* Proposed route: power-of-two equilibration, eliminate supported affine
  equality components, find a strict relative-interior witness on the
  quotient in at most 128 cyclic passes, use frozen Network there; lift x
  on a dyadic grid and recover the original signed duals. Unresolved
  structural, curvature, search or numerical tests must refuse.
* Controls: stock on original data; frozen Network on original data with
  the same generated witness **only where** its matrix and strict-interior
  assumptions are demonstrated. Report non-applicability separately from
  solver failure. Count stock coverage of refusals separately; do not
  accept a fallback without an independent audit.
* Score the actual returned x,y in original units. Require solver success
  and all five previous 1e-6 gates: primal, projected normal, normalized
  complementarity, scaled stationarity, normalized objective interval.
  Independently check the scaled curvature lower bound and all feasibility
  witnesses with fractions. For the upper bound only, permit projection
  onto exact affine equalities followed by retraction to the generated
  relative-interior witness. Never substitute that point in the residuals.
* Passing screen: zero false accepts, no invalid control accepted and
  >=15/16 independently verified proposals in **each** of the first four
  families. Extreme and hidden-equality cases are diagnostic: retain all
  losses. Do not promote to production even on a full pass.
