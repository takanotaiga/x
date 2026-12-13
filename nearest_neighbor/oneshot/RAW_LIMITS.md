# What a first exact answer costs

**The one-query goal remains open.** A scan beat building the tested
indexes for one answer; it did not reliably beat the fastest direct SIMD
scan. A separate known-16 batch result does not change that conclusion.

## Why inspection is linear

Take unsorted, unindexed XYZ records, a legal query q, and no supplied
information about skipped records. On any valid input with nonzero
minimum squared distance, suppose the algorithm leaves one record
uninspected. Replace just that record by q. Every observation stays
identical, but the required distance becomes zero. The answer
cannot be correct on both inputs. This also applies to adaptive inspection
and fixes any random choices of an always-correct search. Thus **Ω(N)
record inspections** in the worst case, including any work called
construction. Fixed SIMD width changes constants, not that order.

With trusted valid input, distance zero can allow an early exit once all
smaller IDs are ruled out. The [checked API](README.md) must also reject
an invalid coordinate anywhere, even after an exact match. Flipping the
sign bit of any unseen valid int32 coordinate forces rejection. A supplied
index or certified order/bounds may rule out unseen sites; constructing
or verifying that certificate is not free. The inspection bound does not imply
N full distances, N DRAM transfers or a specific wall-clock limit.

## What the recorded runs show

Single-thread Xeon Platinum 8573C, GCC 14.2, signed 30-bit XYZ in
12-byte records. Compare within each experiment, not across runs.
Ratios are baseline time / candidate time.

* **[Raw through first hit](README.md#controlled-comparison).** At
  262,144 uniform sites the window took 163 µs versus 34.30 ms for SIMD
  kd, 21.53 ms for BVH and 15.03 ms for grid, including each build.
  But in the [cross-ISA comparison](CROSS.md) it lost to direct scans
  on all three million-site skew seeds (median ratio 0.954×).
* **[Validation proxy](DIAGNOSTIC.md#replaying-a-loss).** At 1,000,003
  skew sites (seed 262019), stream8 evaluated a median 607 full distances
  and took 416.80 µs versus 416.13 µs merely checking the 12,000,036
  logical input bytes. The proxy returns no answer. In the historical
  run and a byte-identical executable replay, direct/stream8 flipped
  from 0.951× to 1.051×. The diagnostic was a separate run.
* **[Reuse](PROGRESSIVE.md#results-and-limits).** Compact built faster
  than the tested kd and grid families on 18/18 seed/size/law medians.
  Delaying the build to query 33 lost all six group medians at both
  33 and 64 queries. By 16,384 queries, including setup, that online
  policy beat kd in 18/18 cases and the grids in 17/18.
* **[Sixteen queries known at entry](QMASK_HOLDOUT.md).** QMask won
  56/56 primary batches against all 41 alternatives (group median ratios
  1.602–2.143×) but lost 14/14 on ties and late arrivals. The experimental
  [guard](QMASK_GUARD_RESULT.md) improved those cases but failed its
  overall gate. Batch latency divided by 16 is not first-answer latency.

**Decision:** no new Q=1 timing is justified by these data. Reducing
arithmetic alone has not produced a dependable lead, and the proxy
does not prove that a faster implementation is impossible.

## Replay stored evidence only

From `nearest_neighbor/oneshot/`, without compiling or timing:

```sh
python3 -B report.py first-65k.csv first-large.csv
python3 -B cross.py cross-results --replay
python3 -B replay.py stream8-results/n1000003_s262019.csv \
  diagnostic-results/replay/original-driver.csv diagnostic-results/replay/diagnostic-driver.csv
python3 -B progressive_report.py progressive.csv
python3 -B qmask_holdout.py qmask-holdout-results
python3 -B qmask_guard_once.py qmask-guard-results
```
