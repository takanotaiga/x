# Predeclared scope: curvature certificates

Standalone opt-in C++20 check on original data. Do not change stock, box or
face. A numerical factorization is only a proposal. Require an exact lower
bound on positive curvature, exact feasibility at the actual binary64 point
and a proven original-unit normalized objective gap <= 1e-7. No accepted
point without an independent rational check. No claims about infeasibility,
recession, equality repair, universal speed or broad superiority.

1. Reuse the exact face experiment's 240 development cases at its original
   seed. Require recovery of all 24 previously refused larger unplanted SPD
   cases; disclose all other families and count any regressions separately.
2. Freeze this plan, candidate and generator before drawing one fresh seed.
   Include 16 cases per family: dense unplanted SPD, scaled banded SPD,
   dense SPD with slack inequalities, SPD with active box constraints,
   nearly singular SPD, singular, indefinite with nonnegative diagonals,
   and exactly impossible binary64 equality. Require >= 80% pooled acceptance
   in the first three groups; no threshold on active or nearly singular
   coverage. Report every family and reason, with no reseeding or tuning.
3. Negative cases must yield no false acceptance; independently check
   curvature and original-unit objective and feasibility of all accepts.
   Include direct tests of bad curvature, tampered certificates, a sub-ULP
   violation, the known near-null example and an objective threshold.
4. If correct, measure the added verification work on the fixed sample
   of 24 larger unconstrained cases: prepare+check versus check with
   previously verified P. Same x, y, tau, proof criterion and compile flags.
   Report preparation separately and account for the first call. No racing
   residual-only solvers against a stronger success criterion.
