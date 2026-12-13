# Proposed gate for charged QMask failover

**Protocol only, frozen before generating any of these fixtures or running
a timing experiment.** See [the optional solver and work audit](QMASK_GUARD.md).
The source freeze covers its header, the new fixture definitions and this
proposal. It is not an execution authorization, result or default change.

## Fixed candidates, inputs and scoring

The contract remains ordinary unsorted int32 XYZ in the signed 30-bit
domain with sixteen known queries, all validated, no prebuilt site index.
Measure the complete batch from raw input and disclosure of the 16 queries
through all 16 exact answers, not a per-query estimate. No Q=1 test.

Reset the method order to the original [42 definitions](QMASK_GATE.md)
including unmodified QMask first, then append `guard::dense_safe` and
`guard::failover`. No counters for timed calls. This gives **44 methods**:

* The fixed candidate is **failover**. No host choice, threshold search
  or prescreening. Every admission pass, map, scalar seed, debt charge,
  alignment packet, suffix re-entry and table/tile setup is timed.
* Original QMask is an explicit overhead or gain reference. This is an
  ablation, not an independent algorithm to beat by 25% when the guard
  does not trigger. Report its measured times, all ratios and paired
  wins. Also report the strongest of **all 43** alternatives including
  this reference, even if faster than failover.
* The other 42 comparators are the original 41, including the original
  checked tile4, all direct kernels and all kd/non-kd build-plus-query
  methods, plus standalone checked dense-safe. There is no free index
  admission. Report dense-safe latency separately, including losses.

Use the fixed [generator](qmask_guard_cases.hpp) in increasing group g,
then t=0..6. Seed 30,000,023 + 262,147·g + 2,027·t for every case.
One continuous MT19937-64(34,912,037) stream for the descending unsigned
rejection-sampled Fisher–Yates shuffle of a reset method order per trial.

| g | N | Laws in order | Role |
|---|---:|---|---|
| 0..3 | 327,683 | broad, skew30, wideMix, slabPatch | primary |
| 4..7 | 1,048,591 | broad, skew30, wideMix, slabPatch | primary |
| 8..9 | 327,683 | ties, late | dense regressions, required |
| 10..11 | 327,683 | burst, denseEnd | diagnostics, always report |

The first ten use the [same law definitions](QMASK_HOLDOUT_GATE.md) on
new sizes and disjoint seeds. For burst, start with broad, set all queries
to the origin and insert 80 origin sites starting at global ID 8,192.
This pressures the guard into permanent fallback even if the remaining
stream is sparse. For denseEnd, broad sites through ID 65,535 then origin
sites for the entire remaining suffix, again with 16 origin queries.
No duplicate-query shortcut. Report all hostile results irrespective of
their direction; never infer a general worst-case latency bound.

**A pass requires every following condition on unrounded wall ns:**

1. For *each* primary group the fastest median of the 42 comparators
   divided by failover median is ≥1.25; in ≥5/7 paired trials failover
   strictly beats all 42 at once. In addition, failover median is
   **≤1.10× the original QMask median** in that group.
2. On **both** dense-regression groups (ties and late), failover median
   is **≤0.50× the QMask median and ≤2.00× the fastest median of all
   43 alternatives**, including standalone dense-safe. A win over QMask
   alone is not enough.

## Bounded execution, if separately approved

One CPU 0 campaign on the original Intel Xeon Platinum 8573C host, single
thread, GCC 14.2, C++20, `-O3 -march=native -ffp-contract=off -Wall -Wextra
-I.. -DXNN_STREAM8`, one separate direct-kernel object additionally
compiled with `-mno-avx512f`; no LTO. Keep the holdout's timer bodies,
128 MiB cache-conditioning procedure before each call, separate index
construction splits and complete wall and thread CPU records. No warm-up,
reshuffle mid-trial, unstated precomputation, retry or trimming. The timer
stops before index destruction.

Before timing, freeze the new runner/replay sources and executable,
check all original solver hashes, independently verify all 3,696 slots,
widths and generated bounds. An untimed preflight may record trigger,
handoff, counts and answer correctness on the fixtures, provided no
per-site state is passed to a measured method, thresholds are unchanged,
and no trials are timed or chosen from these diagnostics. Record all
16 returned site IDs and squared distances for every measured call and
check against the independent 128-bit exhaustive oracle. Show wall/CPU
medians, family and all-control wins, unpooled by size or law. One trial
per method per fixture: 44 × 12 × 7 = 3,696 calls, 59,136 checked answers.
Stop and retain incomplete, **unscored** evidence on any mismatch, failed
validation or 300-second campaign wall limit. No second run.
