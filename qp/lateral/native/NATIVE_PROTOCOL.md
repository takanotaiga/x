# Frozen supplemental native protocol, before timing

Use the 120 synthetic 50-step lateral QPs with original binary64 hashes and audit
from [the parent protocol](../LATERAL_PROTOCOL.md) at
818fcd6014a29f323252c3c839c9e905e1041618. This is a **known**, previously
measured fixture, not a blind evaluation or a broad suite. Only offline API time.

Two separate contracts, no mixing or subtraction of historical Python times:
1. Dense: every method starts with identical dense P,q,A,l,u from the fixture.
   Lower triangular CSR preparation, numerical CSC gathering and native packing
   are charged where needed. Shape-only patterns may be retained.
2. Horizon: start with the same exogenous five-state coefficients. Recondense
   with the common C++ elimination for every dense method on every call; pack
   the HPIPM OCP form directly every call. Charge both conversions, including
   changed-P detection. Exclude common generation of the stage coefficients.
   Before timing, require the independent stage equivalence checks, including
   costs and dual ordering, for every frame. For each HPIPM OCP configuration,
   sequence and lifecycle, require all 40 actual solutions to pass the original
   gate on an untimed preflight. Preserve failed preflights; no time or ratio
   for those cells. No solver adjustment, fallback or retuning after preflight.

Three separate lifecycles per sequence, starting empty: fresh every frame;
reuse workspace but reset iterates; reuse previous solution when supported.
In reset, xqp has no public iterate reset and reconstructs, OSQP cold-starts
after update, ProxQP sets equality-constrained initialization, HPIPM warm_start=0.
In reuse, xqp rebuilds on changed P (every transition for sweep and switch),
OSQP and ProxQP refresh P if changed and retain iterates, HPIPM warm_start=2.
Arc has constant P. Update vectors and bounds every step. Reset does not imply
erasing every numerical scaling parameter, factor or adaptive penalty.

Configurations:
- Stock xqp, unchanged header, 1e-9 absolute/relative tolerances.
- Native C OSQP 1.1.3 builtin double/int, defaults except silent, 1e-9
  absolute/relative tolerances, 4000 iterations, warm start enabled. Check
  intervals 5/25 unpolished; 1/5/10/25 polished.
- Native C++ ProxSuite dense 0.8.4, Eigen 3.4.1; 1e-9 absolute/relative.
- HPIPM 7fea85aad79cb0b1e55364a3cb81dbdb91d96b03, BLASFEO
  1fe2654d7a1c645b8c0bca4c20c4cc32267c2212, stock make targets AVX and
  X64_INTEL_HASWELL. Dense (box I and general D) plus stage (Horizon only).
  SPEED at 1e-9 for stationarity/equality/inequality/complementarity;
  additionally SPEED and BALANCE with 1e-12 complementarity because a
  product tolerance does not bound the projected normal linearly. 80 iterations
  maximum. Classical Riccati in OCP since the stage Hessians are semidefinite.

One CPU, one thread, 4 GiB process address-space limit. At least 85% idle
over a second before timing, 480 s watchdog for the replay including preflight.
Untimed smoke on separate equations. Rotate order across one discarded and
three measured sweeps. Time native C/C++ with steady_clock per frame, starting
before necessary conversion/creation/update and ending after owned primal and
signed-dual output, including destruction at each lifetime end. No Python
dispatch, fixture allocation, independent audit or file I/O in timers.

Report median and nearest-rank p95 (120 frames, failures included), preparation
and solve/output components, first-frame and subsequent wall medians. Record
every failure by configuration and case. Require solved status and all five
original 1e-6 checks, including the exact objective interval and signed duals,
on 120/120 for eligibility. The auditor always uses the original frozen dense
frame, even for horizon runs. First-command difference vs verified stock
dense fresh is diagnostic only. Compare stock to the lowest eligible external
median **in each cell**, also identify best HPIPM and raw medians. Withhold a
ratio if there is no eligible control or no eligible stock result. No recovery
runs after observing performance. A partial replay has no overall ranking.
