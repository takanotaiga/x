# Fixed development screen: factor-free shadow trial

This protocol is for local development data, not the independent generalization
test. Compare the opt-in wrapper against this repository's v16, not an external
solver. The header and v16 inputs are fixed by SHA-256. No changes to candidate,
baseline, cases, thresholds, or timings after seeing any development timings.

Hypothesis: enough independent or weakly coupled contacts permit multiple
local corrections in the cost of a factorization, on both sparse and dense
problems with adequately scaled curvature. Expect poor behavior on near-null
curvature, strongly coupled active rows or redundant constraints. The screen
must show a solve improvement, not just a cheaper constructor.

* Two sizes n=96 and n=288. One deterministic problem each for nonlocal
  sparse links, short signed windows, diagonal-plus-dense exposure constraints
  with boxes, dense interactions, weakly shifted chain with many active
  differences, rank-deficient paired Laplacians with boxes and extra intervals,
  and a separable box control. No historical or production instances. Generator
  in trial_dev.cpp: MT19937 seeded 427611+n+31337*family (zero-based order
  above), dyadic entries; planted primal and signed dual, exact stationarity
  by construction, independent check before running. No supplied labels to
  solvers. Hessians are sums of PSD two-coordinate blocks and nonnegative
  diagonals.
* Cold solves, abs_tol=rel_tol=1e-8; stock, stock with accelerate_cold and
  project_updates enabled, trial with stock fallback. Same lower-CSR P and
  CSR A, constructor copies included on every call. One discarded cold call
  per case and method, then seven measured cold calls each, rotating order.
  The three measured intervals are setup (through constructor), solve
  (including any trial audit, fallback setup and fallback solve), and release
  (including collection of trial counters). Total is the sum per sample,
  excluding external audit, data generation, I/O and result destruction.
  Steady clock nanoseconds, p50 median and p95 nearest rank (max for seven).
  Include all measured attempts, including failed statuses and fallback cost.
* Independent long-double check on original, unshifted problem per call:
  solved status and finite vectors, max interval violation, max signed
  projection residual |Ax-clip(Ax+y,l,u)|, stationarity infinity norm,
  absolute max slack times multiplier on its signed side, and absolute
  objective difference divided by (1+|planted optimum|), each <=1e-6.
  These are numerical tests, not exact proof of optimizer accuracy.
* Per cell, compare the trial median to the fastest control verifying 7/7
  separately for solve-only and total. A signal requires trial accepted
  7/7 without fallback, verified 7/7, at least 1.50x solve and 1.25x total.
  A local cross-shape signal requires **two of the first six families at
  both sizes** and no cell (including separable) with fewer verified calls
  than either control. Require all six at both sizes with the same coverage
  for a full-screen signal. Failure to reach these gates means no such claim.
  An accepted result is factor-free. Report work on the successful and
  rejected paths; counters are not assumed to have equal costs.
* Linux, one idle logical CPU (at least 90% idle over 2 s beforehand,
  pinned throughout binary execution), at most 4 GiB virtual memory and
  420 s for the only measured replay. g++ -std=c++20 -O3 -march=native
  -ffp-contract=off -Wall -Wextra -pedantic. No external dependencies in the
  solver; Python stdlib for guard and reducer. Incomplete output is invalid.
  Retain raw samples, hash and compact aggregates. This is one local screen,
  not evidence for all QPs or a recommendation for default dispatch.
