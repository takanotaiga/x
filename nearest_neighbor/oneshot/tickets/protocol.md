# Ticketed first-answer gate (before sampling)

The [old fixed parallel split](../PARALLEL.md) has already been measured.
Hypothesis: a caller doing useful work while the second lane starts, and
both lanes taking their next 16,384-record tile on demand, shortens the
critical path under unequal progress. Carry one local incumbent through
successive claims. Do not publish or synchronize distances between lanes.
Use a single aligned sequential SIMD pass, with an exact XYZ bitmask per
block rather than folding unrelated sites, and no software prefetch.
Do not select a kernel or tile size after measuring.

**Domain.** Signed-30-bit XYZ, 12-byte unindexed AoS, one exact squared
Euclidean nearest neighbor with original-ID ties. Use the existing
`stream::Data` generators `broad` (uniform) and `skew30` (independent
quartic axes), both spanning the wide coordinate domain. For each N in
262147 and 1000003, use three new uniform nonzero 63-bit seeds drawn
after freezing code and protocol. Seven different queries per seed,
generated immediately following the N sites. Same seeds for all regimes,
not independent samples between regimes or sizes. Randomize method order
per query with the recorded generator. Every method sees the same raw
sites and query. No index, layout conversion, validation, incumbent or
query state may carry over. Oracle is exhaustive, checked outside timing.

**Schedule.** Linux x86-64, GCC 14 C++20, native (AVX-512F/VL/BW,
BMI2, CLFLUSHOPT), plus a separate object targeting AVX2 with AVX-512F
disabled. Restrict processes to two logical CPUs (5,6 for this run).
Do not independently pin worker threads. Alternate regime order by
size/seed position. One process per (size, seed, regime), both laws.
Issue CLFLUSHOPT on every input cache line and MFENCE before every timed
call, not a guarantee of a particular cache residency or DRAM traffic.
Clone/startup of a new process is not timed. No trimming, rerunning
losses, or combining historical host/eviction measurements.

* Cold: one caller plus one newly created jthread. Include launch, join,
  destruction, validation, all tile assignment, local search and reduction.
* Pool: one caller plus one ready worker, no retained input. Include
  dispatch, completion and reduction. Report setup/stop **separately**
  once per group, not as though reusable workers were free to create.
* Compare the ticket candidate to the same carry kernel on fixed halves;
  20 stock kernels on fixed halves, ticket claims with per-tile restart,
  and serial (AVX2 and AVX-512: 14 checked direct including partial,
  5 stripe variants, plus Dual16); fresh SIMD kd256, compact24 and flat8
  indexes on fixed halves. The same scheduler handles all parallel methods.
  Index wall time includes validation, building both shards and producing
  the exact answer, but excludes index destruction. Report overlapping
  per-lane construction durations separately; do not add them. No cached
  index, no two-query amortization. No single-core superiority claim.

**Decision.** For each (mode, N, law, seed) divide the fastest of all
64 control medians by the candidate median (wall time). Greater than 1
favors tickets. Pass only if all 24 ratios exceed 1 and each of the
eight (mode, N, law) geometric means across seeds is at least 1.10,
with every answer and all validity checks correct. Also report the
best same-budget direct, best serial, index and fixed-half comparisons;
none rescues a failed gate. Count paired trials strictly faster than
all controls. This is a local screening threshold, not the user's
broader breakthrough target. No change to the default.
