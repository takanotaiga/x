# Changing-Hessian dense replay: before implementation and timing

The native replay lost both dense changing-P **reuse** cells to HPIPM.
The public matrices change in 2,500/2,500 entries on all 78 transitions
and every change has numerical rank 50 (NumPy default). Do not assume a
diagonal/low-rank update. Test instead a reverse Cholesky factor rebuilt
on changed P, keeping only a small signed working set across frames.
Transform an active normal only through its supported prefix. Cap the
working set at 12 rows and 16 projection attempts. On breakdown, exhausted
budget or a failed numerical guard, include a full stock call and guard
in the candidate time. No changes to stock. This is an opt-in specialization
for small dense SPD problems with box and adjacent differences, not a
general solver claim.

* Primary: both public 40-frame sweep and switch, hash-pinned as in
  ../native/native.json. Replication: a new changing lateral sequence and
  an independently generated dense non-lateral sequence with scattered
  active contacts. Also report a separate >12-active stress sequence to
  expose fallback cost. All N=50, A=[I; I-shift], P >= .25 I, finite
  bounds and a strict feasible constant center. Draw one public 64-bit seed
  after freezing source for all three new sequences, no selection.
* Controls: all 11 unmodified dense wrappers and configurations from
  ../native (stock, six C OSQP variants, C++ ProxQP, three dense HPIPM).
  Same dense input arrays and outputs. No horizon comparison. Candidate
  uses C++20/STL only, including its stock fallback.
* Require status success and pass the **same timed floating-point guard**
  plus all five previous exact 1e-6 gates in original units on **every**
  measured call in a cell. The independent integer/Fraction auditor checks
  the Hessian lower bound, primal, projected normal, signed complementarity,
  stationarity and normalized objective interval outside the native timer;
  it is not a deployed certificate. Publish maxima, failure and fallback
  counts. Never score a failed cell as a win.
* One discarded pass then twelve measured repeats with rotated order (each
  method in every position), always a new empty workspace per sequence.
  Per-frame native steady-clock totals include detection, construction,
  conversion/update, solve, output copies, fallback, numerical verification
  and final release. Also give raw control medians/tails without their
  verification, first-frame medians, and mean including all setup; do not
  drop failures. Exclude generation, Python dispatch, independent exact
  audit and I/O. Median and nearest-rank p95 over 480 calls per cell.
* Pass the primary experiment only if both public changing-P cells meet
  the complete accuracy gate, with stock and at least one dense HPIPM
  configuration eligible, and beat the fastest eligible control by >=1.5x
  p50 AND >=1.25x p95 (best selected separately). Apply the same test
  independently to both fresh replication cases. Stress is diagnostic,
  not a primary gate. No adjustment or reruns after first timings.
* One CPU, one thread, 4 GiB address space, 480 s watchdog. Time only if
  pinned CPU and aggregate host are >=90% idle over one second just
  before replay. Run separate untimed smoke and sanitizer checks first.
