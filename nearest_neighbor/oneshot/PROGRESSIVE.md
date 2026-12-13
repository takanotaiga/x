# Progressive: raw first, compact grid if queries continue

[The one-shot scan](README.md) does not build an index. Repeating it for
every query is expensive. This optional API returns the first exact result
using that same scan, then switches **once** to a compact index after a
fixed number of calls. No background work, conversion, setup cache or
knowledge of future queries is assumed. There is a real promotion delay.

```cpp
#include "compact.hpp"
std::vector<xnn::Point> points{{-1,2,3}, {1,2,3}};
xnn::stream::Progressive online(points);   // borrows, no data read yet
auto first = online.nearest({0,2,3});       // id 0, d² 1
// online.nearest_many(queries.data(), queries.size(), answers.data());

// Alternatively, pay for the index up front when many queries are certain.
xnn::stream::Compact eager(points);
auto answer = eager.nearest({0,2,3});
```

- The online object borrows a **live, immutable vector**; it is stateful
  and for one caller at a time. The eager object owns a snapshot. Both
  use the [same integer and tie contract](../README.md). Batch output
  storage must have room for all answers and not overlap the inputs.
- Default: the first 32 successful calls scan raw points. On call 33 the
  online object builds the grid and uses it immediately. A batch counts
  as its individual queries. A second constructor argument sets the delay
  (minimum one). This is a fixed heuristic, not an optimal threshold.
  Prefer the plain scan for isolated queries, or the eager index when a
  promotion pause is unacceptable and construction can happen initially.
- `bytes()` reports retained dynamically allocated index storage,
  excluding the caller's vector and transient build workspace. It is
  zero before promotion. `indexed()` distinguishes an empty built index
  from a still-unpromoted one.

## Compact layout and correctness

For k sites, find integer bounds and select the coarsest power-of-two
pitch yielding at least `max(8, floor(k/load))` cells, or unit pitch if
this is impossible. Start at a pitch no larger than the widest nonzero
coordinate span. Repeatedly halving the pitch increases the number of
cells by at most eight times. The default load is 24, not a guarantee
of occupancy. Map positions by subtract-and-shift; histogram, prefix-sum
and scatter the original sites with their IDs directly to consecutive
16-byte records. No full copy of root sites or per-leaf SIMD padding
is required. Repartition only bins of more than 64 points when pitch
exceeds one. Reuse the same scratch vector across all recursive calls.
Unit-pitch coincident sites use their minimum ID.

The exact cell-box traversal is the same as the adaptive
[FacetGrid traversal](../ANALYSIS.md). Only a **strictly greater** lower
bound excludes a cell. On AVX-512 a load of eight contiguous records
starting in a short leaf can include additional points from the next
leaf. They are also legitimate sites: taking their minimum cannot invent
a better-than-optimal result or erase a smaller-ID tie. Seven valid copies
at the end of the allocation make every load safe. Lanes are compared
by distance then by original ID. Other targets use scalar leaves here;
the initial scan retains its separate SIMD dispatch at compile time.
Batch prefetch visits prospective home cells only as a cache hint,
never as a proof a neighbor can be excluded.

A dense child's widest nonzero span is less than its parent's pitch,
so its pitch at most halves. With signed 30-bit coordinates there are
at most 30 levels. Each level has linear construction work and storage;
the bounds are O(n L) for build, storage and worst-case query with L≤30.
A one-shot prefix still reads every site per call. This does not beat
a general lower bound or establish a new expected asymptotic record.

## Protocol

From `nearest_neighbor/oneshot/`:

```sh
flags="-std=c++20 -O3 -march=native -I.."
g++ $flags progressive_check.cpp -o progressive-check
./progressive-check
g++ $flags progressive.cpp -o progressive
./progressive 64 1 36 > smoke.csv
mkdir -p progress
for seed in 620639 311981 607301; do
    for n in 65536 262144; do
        taskset -c 4 ./progressive "$n" 3 "$seed" > "progress/n${n}_s${seed}.csv" || exit 1
    done
done
python3 progressive_report.py progress/*.csv
python3 progressive_report.py progressive.csv   # bundled run
```

Use an available logical CPU or omit `taskset`. The standalone check
compares 64,231 queries against brute force with four eager load targets
and three promotion delays, exercising both APIs. It passed AVX-512,
AVX2 and portable builds, including AddressSanitizer + UBSan for native
and scalar paths (leak detection disabled).

[Trial-level data](progressive.csv), GCC 14.2, shared Xeon Platinum 8573C,
AVX-512F+VL, one thread on logical CPU 4. There are three independent
seeds and three paired rounds per seed, size and law. Within each round
all methods see the same unmodified input and query stream. Shuffle
method order and touch a separate 128 MiB conditioning buffer before
each method. Time once **from before object creation**, recording
cumulative wall times at prefix lengths 1, 8, 32, 33, 64, 256, 1,024 and
16,384. Promotion time is the difference between prefixes 33 and 32,
not a separate charge added to the total. Destruction is not timed.

- `online` answers one query at a time, without looking ahead.
  `online-batch` and `compact` use their batch interfaces between
  checkpoints. Batched k-d baselines have leaf sizes 32, 64, 128 and
  256. Grid baselines are the exact flat and adaptive FacetGrid variants
  with load eight. All reusable indexes start from scratch per trial.
- Through 64 queries only, additionally measure unindexed full SIMD raw
  scans with prefetch 256 and 512, plus standalone `window` as an internal
  check. The latter is not counted as an independent control. After
  64 the baseline set is the **indexed** methods alone. This is a
  lifetime-cost study, not a substitute for the stronger
  [cross-ISA single-query comparison](CROSS.md).
- All 7,972,992 measured answers were compared to a separate leaf-16
  k-d reference. The first 64 and each 1,024th reference answer of
  every stream were checked exhaustively (4,320 checks). The 64-site
  smoke test checks every reference answer exhaustively.

## Results and limits

Columns for the best k-d and grid build are in ms. MiB refers to the
compact index. The first result and promotion columns refer to
`online`. Totals include everything up to 16,384 answers. Among controls
in each family use the lowest per-method median at each checkpoint on
each seed. Report the median across seeds, taking ratios within seeds
first; a ratio above one favors the named candidate.

| n | law | eager build ms | best k-d | best grid | MiB | first µs | promotion ms | online total ms | batch total ms | k-d/online × | grid/online × |
|--:|:--|--:|--:|--:|--:|--:|--:|--:|--:|--:|--:|
| 65536 | clustered | 1.379 | 5.216 | 2.294 | 1.132 | 28.099 | 1.422 | 6.498 | 8.031 | 1.309 | 1.456 |
| 65536 | skew | 1.365 | 5.159 | 2.677 | 1.134 | 29.027 | 1.321 | 4.955 | 5.682 | 1.600 | 1.719 |
| 65536 | uniform | 1.248 | 5.760 | 2.112 | 1.031 | 29.059 | 1.075 | 3.712 | 3.557 | 2.444 | 1.253 |
| 262144 | clustered | 6.350 | 24.975 | 10.404 | 5.032 | 106.094 | 6.084 | 15.122 | 15.653 | 2.093 | 1.395 |
| 262144 | skew | 5.369 | 26.885 | 9.958 | 4.535 | 104.393 | 5.107 | 12.699 | 13.644 | 2.564 | 1.587 |
| 262144 | uniform | 5.957 | 33.677 | 10.577 | 4.250 | 114.596 | 4.807 | 11.887 | 11.807 | 3.035 | 1.257 |

Median [seed range] for eager compact and the online API:

| n | law | k-d/compact build | grid/compact build | grid/compact total | k-d/online total | grid/online total |
|--:|:--|--:|--:|--:|--:|--:|
| 65536 | clustered | 3.972 [3.159, 4.040] | 1.664 [1.402, 2.329] | 1.557 [1.532, 1.792] | 1.309 [1.271, 1.437] | 1.456 [1.369, 1.580] |
| 65536 | skew | 3.779 [3.500, 4.479] | 1.910 [1.642, 1.961] | 1.869 [1.594, 1.900] | 1.600 [1.572, 1.765] | 1.719 [1.541, 1.779] |
| 65536 | uniform | 4.990 [4.614, 5.124] | 1.665 [1.445, 2.123] | 1.455 [1.361, 1.477] | 2.444 [2.396, 2.568] | 1.253 [1.211, 1.264] |
| 262144 | clustered | 4.039 [3.887, 4.059] | 1.619 [1.487, 1.857] | 1.806 [1.590, 1.858] | 2.093 [1.831, 2.127] | 1.395 [1.338, 1.395] |
| 262144 | skew | 4.979 [4.654, 5.732] | 1.905 [1.737, 1.993] | 2.054 [1.973, 2.203] | 2.564 [2.145, 2.835] | 1.587 [1.577, 1.623] |
| 262144 | uniform | 5.977 [5.513, 6.043] | 2.173 [1.665, 2.252] | 1.727 [1.387, 1.780] | 3.035 [2.883, 3.211] | 1.257 [0.960, 1.406] |

Best measured baseline / online wall time at each cumulative query count:

| n | law | 1 | 8 | 32 | 33 | 64 | 256 | 1024 | 16384 |
|--:|:--|--:|--:|--:|--:|--:|--:|--:|--:|
| 65536 | clustered | 1.071 | 1.800 | 1.995 | 0.434 | 0.772 | 1.228 | 1.346 | 1.309 |
| 65536 | skew | 1.125 | 1.492 | 1.414 | 0.341 | 0.669 | 1.420 | 1.464 | 1.572 |
| 65536 | uniform | 1.046 | 1.511 | 1.487 | 0.423 | 0.819 | 1.436 | 1.447 | 1.253 |
| 262144 | clustered | 1.053 | 0.952 | 0.915 | 0.306 | 0.602 | 1.217 | 1.448 | 1.395 |
| 262144 | skew | 1.023 | 0.955 | 0.950 | 0.355 | 0.682 | 1.192 | 1.251 | 1.587 |
| 262144 | uniform | 0.915 | 0.795 | 0.902 | 0.346 | 0.686 | 1.441 | 1.455 | 1.257 |

The eager build beat both families on all 18 seed/size/law medians.
At 16,384 queries, including the entire initial scan sequence, the online
API beat the tested k-d family in 18/18 cases and the grid family in 17/18
(one 262,144-site uniform seed was 0.960×). Batching was not consistently
beneficial. **At 33 and 64 queries the online API lost in all six group
medians**, and earlier short sequences also had losses. The first-pass
limitation remains: this mode cannot make an unindexed scan sublinear
or guarantee an improvement over the fastest direct scan.
