# Supplemental asymmetric starts, before their single run

The original frozen test's symmetric boxes made strict interior search
trivial whenever an explicit relative interior existed. Keep that test
and all solver, guard, driver and audit bytes fixed. No timing or tuning.

Generate one new public seed after freezing this supplement. Use eight
N=12 and eight N=24 cold inputs per topology. Center a thin difference
corridor on an exogenous profile. A narrow box anchors one end of each
component, all other boxes have midpoints displaced to the same side.
Check in exact arithmetic that a feasible point exists and the initial
box midpoint is infeasible. Never pass the profile to either solver.

* Pairs: many disconnected two-node components.
* Chain: a single long component, shuffled edge order.

Retain the original 128-pass cap. Report witness discovery, passes,
proposals, normalized fallback and independent exact original-unit
coverage of all three methods. The separate start test succeeds on a
topology only with >=15/16 audited returns and zero false accepts. Retain
all misses; this is not a change to the earlier gate.
