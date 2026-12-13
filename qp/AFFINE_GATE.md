# Affine presolve development gate: stop

[Pre-run protocol](AFFINE_PROTOCOL.md) · [Untimed prototype](AFFINE.md) ·
[Frozen gate hashes](affine-gate-freeze.sha256) · [All measured calls](affine-calls.csv) ·
[Group results](affine-results.csv) · [Run record](affine-run.txt) · [Verdict](affine-score.txt).

**Do not promote this path.** All four unplanted equality targets passed the
independent quality gate and improved on both v16 variants. But the median
fastest verified external time / wrapper time was only **0.699×** versus
the required 1.5×. The wrapper won only 1/4 versus the required 3/4, and
that nominal win was 0.34% with overlapping samples. No larger confirmation,
new default or broad performance claim follows.

The early descriptions in the linked protocol and prototype are preserved as
frozen before this one development run. No public cases were used.

## Cold end-to-end results

Wall milliseconds, median of three measured new instances per method and
case. Ratios are per-group time of comparator divided by wrapper time.
They use the faster **verified** v16 option and the fastest **verified**
external control separately. A ratio below one means the wrapper lost.
Rounding is for display; the stop rule uses integer nanoseconds.

| ID | Target | Wrapper | Best v16 | External | External / wrapper | v16 / wrapper |
|---|---|---:|---:|---:|---:|---:|
| 0 | Dense rank 24, n=96 | 5.111 | 11.236 | PIQP dense 1.868 | 0.365× | 2.198× |
| 1 | Dense rank 48, n=192 | 34.701 | 112.071 | ProxQP dense 34.820 | 1.003× | 3.230× |
| 2 | Sparse SPD, n=192 | 3.552 | 14.762 | PIQP sparse 3.299 | 0.929× | 4.156× |
| 3 | Sparse SPD, n=768 | 103.717 | 877.248 | OSQP interval 10, 48.709 | 0.470× | 8.458× |

The median best-v16 ratio was **3.693×**, above the internal 2× gate.
Exactly half the variables were removed on every target, with no fallback.
This reduced work without eliminating the cost of the remaining solve. In
ID 3 the adapter recorded 17 factorizations for the wrapper and 16 for
cold-accelerated v16; the wrapper still took more than twice OSQP's time.
There is no separate timer isolating presolve from factorization here.
On ID 1 the three wrapper calls ranged from 34.627 to 37.012 ms versus
31.737 to 36.755 ms for the qualifying dense ProxQP control. Three samples
on a shared machine cannot resolve such a small nominal win confidently.

### Controls, never counted as additional targets

| ID | Case | Route | Wrapper ms | Default v16 ms | Fastest verified external ms |
|---|---|---|---:|---:|---:|
| 4 | Dense n=96, no equalities | bypass | 11.876 | 11.983 | PIQP dense 1.839 |
| 5 | Sparse n=768, no equalities | bypass | 11.419 | 10.270 | OSQP interval 10, 56.449 |
| 6 | Sparse n=192, unsupported equality ratios | bypass | 14.075 | 13.752 | OSQP interval 10, 4.068 |
| 7 | Difference graph n=768 | reduced | 1.744 | 129.074 | OSQP interval 25, 8.698 |

The median no-reduction ratio was **1.024×** wrapper/default (limit 1.10).
ID 5 individually regressed to 1.112×. ID 7 was 4.99× faster than the
eligible external and 72.43× faster than the better v16 variant. It is a
separate structure-friendly control and cannot rescue the target verdict.

## Quality and exclusions

[Generator and exact arithmetic](affine_cases.py) ·
[Owned-copy adapter](affine_bridge.cpp) · [Packet worker](affine_gate.py) ·
[Decision replay](affine_score.py).

All 78 packets finished in the single run (32.016 s inside the campaign),
one discarded and three measured fresh instances each. Every method returned
a solved status. Of **234 measured calls, 222 passed** the independent
criteria. All 24 wrapper calls and 48 v16 calls passed; no comparison was
missing. In particular all targets and controls used the same exact
original-coordinate primal, dual, projection, signed-complementarity and
objective-interval width gates. The interval uses a rational retraction onto
the generating equalities, strict-center interpolation for the primal bound,
and a lower bound from the original curvature floor or the compact box.
CSV metrics and interval endpoints are rounded after exact comparisons, so
use the recorded width rather than subtracting displayed endpoints.

All twelve exclusions were PIQP results marked solved that missed the
common **projection residual** gate of 10⁻⁶. Each listed miss occurred
on all three trials; the other four metrics passed.

| ID | Method | Projection residual | Median wall ms |
|---|---|---:|---:|
| 1 | PIQP sparse | 2.624×10⁻⁵ | 51.372 |
| 1 | PIQP dense | 2.624×10⁻⁵ | 13.588 |
| 6 | PIQP sparse | 6.272×10⁻⁶ | 2.958 |
| 7 | PIQP sparse | 1.624×10⁻⁴ | 6.478 |

PIQP dense on ID 1 was substantially faster than the wrapper before the
gate. Its result is not counted as a certified comparison. This exclusion
describes our external gate, not a claim about PIQP's own stopping contract.
No settings were revisited or trial replaced.

## Replay

From the QP directory, the following replays the **decision from recorded
trials**, not a rerun of native solves. The CSV records input and returned
point fingerprints, per-trial wall and native durations, diagnostics,
rounded residuals, bounds and exact-check Boolean outcomes, not full x,y.
To independently recompute all certificates, regenerate the inputs and
run the native calls with the source and pinned packages below.

```sh
sha256sum -c affine-freeze.sha256
sha256sum -c affine-gate-freeze.sha256
export OMP_NUM_THREADS=1 OPENBLAS_NUM_THREADS=1 MKL_NUM_THREADS=1
python affine_score.py affine-calls.csv affine-run.txt > /tmp/affine-results.csv
cmp /tmp/affine-results.csv affine-results.csv
```

Machine: Linux x86-64, GCC 14.2, one logical CPU 7. Python dependencies:
NumPy 2.5.5, SciPy 1.18.1, OSQP 1.1.3, PIQP 0.8.1 and ProxSuite 0.8.4.
No solver dependencies are added to the C++ prototype. Fresh-run recipe
(outcomes and wall times may change on a different machine):

```sh
taskset -c 7 g++ -std=c++20 -O3 -march=native -fPIC -shared -Wall -Wextra -Werror -pedantic affine_bridge.cpp -o /tmp/affine-gate.so
taskset -c 7 timeout --kill-after=1s 176s python affine_gate.py --lib /tmp/affine-gate.so > /tmp/affine-calls.csv 2> /tmp/affine-run.txt
taskset -c 7 python affine_score.py /tmp/affine-calls.csv /tmp/affine-run.txt > /tmp/affine-replay.csv
```

Keep the same environment variables. Packets have a 2 GiB address-space
limit and 10-second deadline. The aggregate watchdog is below 180 s; an
incomplete campaign must be archived without scoring. The dispatch order
rotates by three slots per case. Timings include conversion from full CSR,
ownership, setup and solving, normal recovery/guards or bypass, output
snapshots and destruction, but not input generation, loading a library,
transferring the worker packet or independent rational audits. Reference
timings use the unchanged v16 adapters. The two v16 configurations and
the wrapper share a one-shot C++ adapter with the same input copies;
any additional wrapper copies are charged. All requested solver
tolerances were 10⁻⁸; the wrapper retains the frozen tighter inner
tolerance. No certificate was needed from a solver for these eight
feasible compact QPs; the earlier untimed exact ray tests remain separate.
