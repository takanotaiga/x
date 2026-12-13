# Stripe window: first exact answer from an unindexed vector

Use this for **one query over raw points**, not for thousands of searches
against the same static index. There is no coordinate conversion, sort,
bounding box, hidden packed copy, or index construction. The input is the
original 12-byte `Point{x,y,z}` array. The checked API validates every site
and the query on each call, even after finding a zero-distance match.

```cpp
#include "one_shot.hpp"
std::vector<xnn::Point> raw_points{{1,2,3}, {-1,2,3}};
auto hit = xnn::stream::nearest(raw_points, {0,2,3});
// hit.id == 0, hit.d2 == 1; equal distances prefer the lower input index
```

The [integer contract](../README.md) is unchanged: signed 30-bit coordinates,
at most 2^29 input sites, exact 64-bit squared Euclidean distance, empty
input gives the sentinel hit. No quantization of arbitrary real inputs
is assumed. AVX-512F, AVX2 and portable scalar paths are compile-time choices.

## Why stripe folding works

1. Obtain an incumbent from at most 32 initial sites. Let
   `R = min(2^30-1, floor(sqrt(best.d2)))`. The square root is an estimate,
   corrected against exact integer squares. Any point that can win, including
   on a tie, satisfies `abs(point[d]-query[d]) <= R` on each axis.
2. Process four blocks at a time. Each block is exactly three contiguous
   SIMD loads, covering 16 whole triples with AVX-512 or eight with AVX2.
   The interleaved query pattern rotates at vector boundaries. AVX-512
   uses an unsigned range comparison on `p - (q-R)` against `2R`.
   All valid differences are within ±(2^30−1), so a negative result after
   adding R wraps above the threshold, never into a false in-range value.
3. Across the four blocks, OR the in-range bits for each coordinate lane.
   In the AVX-512 kernel this is the complement of four masked comparisons
   that retain the lanes outside the interval in *every* block. The AVX2
   kernel takes a per-lane minimum absolute displacement. Concatenate the
   three masks and AND each x bit with its y and z bits, including triples
   spanning two loads.
4. The x, y and z bits can come from **different sites**. This can only
   add false positives. If a lane survives, compute the exact squared
   distances of all four corresponding sites, taking the lexicographic
   minimum of distance and original ID. This last tie check matters because
   the stripe order is not necessarily input order. Tighten the radius
   between groups. Finish whole residual blocks and the scalar tail.
5. Separately, OR all coordinates after adding 2^29 modulo 2^32. A high
   bit in the top two positions means at least one coordinate was invalid.
   This check is fused into the loads, not delegated to the caller.

This takes **Θ(n) total work and O(1) additional storage**. There is no
sublinear worst-case algorithm for unrestricted single queries without
preprocessing: on an input without a zero-distance match, changing an
uninspected site to the query could change the answer. The optimization
reduces full distance calculations and data rearrangement, not input reads.

For intuition, suppose independent sites have mass bounded above and below
by constant multiples of `1/W³` on a W-by-W-by-W lattice. Conditional on a
fixed query there, after t sites the expected cube volume fraction
`E[((R+1)/W)^3]` is `O(1/t + 1/W³)`: the nearest-radius tail is bounded by
`exp(-Ω(t (r/W)³))` up to radius W, with at most a constant-factor extension
to the diameter. This follows by inscribing a small cube pointing into the
support in the query ball. For a stripe, take the union over the 4³ choices
of source sites for x, y and z. Each choice has probability at most a
constant times that volume fraction, even when two coordinates come from
one site (sum the joint upper mass bound over unused axes). The prior radius
is independent of the new sites. Thus expected **complete distance**
evaluations are `O(log(n+1) + n/W³)` for fixed-width stripes, including the
fixed prefix and tail. This is not an asymptotic runtime claim. It does not
assume the quartic distribution is bounded or that every partial-distance
algorithm is slower.

## Reproduce

Run in `nearest_neighbor/oneshot/`:

```sh
g++ -std=c++20 -O3 -march=native -I.. check.cpp -o check
./check
g++ -std=c++20 -O3 -march=native -I.. bench.cpp -o first
./first 8193 2 937 uniform
mkdir -p results
for n in 65536 262144; do
    for seed in 937 1009 2041; do
        taskset -c 4 ./first "$n" 7 "$seed" > "results/a${n}_s${seed}.csv" || exit 1
    done
done
taskset -c 4 ./first 1000003 5 271828 > results/million.csv
awk 'NR==1||FNR>1' results/a*.csv results/million.csv > measured.csv
python3 report.py measured.csv
python3 report.py measured.csv --metric cpu_ns
python3 report.py measured.csv --metric warm_ns
```

Change the logical CPU or omit `taskset` as needed. On AVX2 hosts use
`-mavx2 -mno-avx512f` instead of `-march=native`; a portable check uses
`g++ -std=c++20 -O2 -fsanitize=undefined -fno-sanitize-recover=all -I.. check.cpp -o check`.
All three paths passed 79,280 raw-query cases plus rejection and square-root
checks. Cases include each possible winning lane, ties across stripes,
unaligned subspans, adversarial order, integer extremes, coincident points,
highly skewed geometry and invalid sites following a zero-distance match.

## Controlled comparison

Trial-level CSVs: [65,536](first-65k.csv), [262,144 + 1,000,003](first-large.csv), GCC 14.2, Xeon Platinum 8573C virtual CPU,
AVX-512F+VL, one thread on logical CPU 4 of a shared machine. Samples use
the same [three laws](../README.md#measurement-protocol) as the static
experiments. For each seed and trial, every method receives identical
original sites and queries. Shuffle the order of methods; before **each**
method touch a 128 MiB eviction buffer. This is a conditioned first pass,
not proof of a cache miss on every access.

- `window`, `raw`, `raw-pf`, `partial`: zero-build folded scan, all-distance
  SIMD directly on AoS (with and without a matching 256-site prefetch),
  and short-circuiting scalar partial squared distance. No prepacked
  full scan is used. All costs are included once.
- `kd8` through `kd256`: six balanced k-d leaf sizes. `bvh32`, `bvh64`,
  `bvh128`: a separate top-down tight-AABB hierarchy, midpoint splits
  with median fallback for pathologically unbalanced partitions, nearer
  boxes visited first. `flat8` and `facet8`: an exact regular grid and
  its density-adaptive version. These indexes are rebuilt from scratch
  for each first answer. Their construction includes initial validation,
  allocations, partitioning, bounds and SIMD packing. The first-result
  clock stops before destruction.
- `total_ns` is elapsed raw data to first result. `build_ns` and
  `first_query_ns` split it; `cpu_ns` tracks process CPU for the same
  phase. Then `warm_ns` records cost per query for 16 other independent
  queries without rebuilding, using batched k-d descent. Each first and
  subsequent answer is checked against exhaustive search. Work counters
  are collected separately. `point_lanes` counts scanned raw tuples or
  visited leaf lanes including padding; `full_distances` is logical
  complete 3-D distances, not total instructions. The indexed query
  counters exclude construction. `bytes` is retained index capacity,
  not peak RSS. A zero here means no retained index, not zero stack use.

For each seed, select the smallest median time in each baseline family.
Report medians across seeds, with speed ratios computed within each seed
first. The raw family includes **both** all-distance variants and the
partial-distance scan. Every time below is in microseconds from raw
input through the first exact answer.

| N | law | window | best raw | raw/window | best k-d | best BVH | best grid | full distances |
|---:|:--|--:|--:|--:|--:|--:|--:|--:|
| 65,536 | uniform | 33.35 | 35.95 | 1.077 | 5,564 | 2,775 | 2,456 | 576 |
| 65,536 | clustered | 36.86 | 41.08 | 1.237 | 6,640 | 7,560 | 3,403 | 116 |
| 65,536 | skew | 32.70 | 43.17 | 1.296 | 6,856 | 3,865 | 2,548 | 360 |
| 262,144 | uniform | 162.80 | 181.02 | 1.112 | 34,300 | 21,526 | 15,035 | 784 |
| 262,144 | clustered | 156.45 | 179.07 | 1.140 | 34,564 | 40,433 | 14,540 | 132 |
| 262,144 | skew | 155.73 | 157.29 | 1.020 | 32,145 | 26,931 | 14,895 | 576 |
| 1,000,003 | uniform | 1,009.27 | 805.22 | 0.798 | 167,939 | 70,804 | 57,470 | 887 |
| 1,000,003 | clustered | 1,054.40 | 1,252.67 | 1.188 | 167,117 | 165,312 | 57,584 | 191 |
| 1,000,003 | skew | 1,347.45 | 1,177.22 | 0.874 | 183,768 | 105,859 | 67,844 | 771 |

**Limits.** The million-site result is just one seed and five trials.
The window beats building an index for the first answer here, but it
**loses to an optimized raw scan** for million-site uniform and skew,
and the 262,144 skew gain is marginal (one seed ratio 0.999886). Individual trials vary; the first
two sizes use seven trials and three seeds. It is not a universal win.
Every point still has to be read, so memory bandwidth can dominate.
Once a reusable index is built, its queries are much cheaper: for example,
the 262,144 uniform warm k-d batch averaged about 0.68 µs per query
versus 103.43 µs for this scan (median over seeds). The two modes solve
different usage patterns.

## Additional paired raw-only trials

To check the especially noisy million-site run, a second campaign
measured just the four no-build methods. Nothing about the kernel changed.
It uses three seeds (271828, 314159, 161803), 21 independently shuffled
trials each, the same 128 MiB conditioning and 16 subsequent queries.
The 271828 million-site run reuses the first five inputs from the full
campaign, so the two campaigns are reported separately, not pooled.
[262,144 trial rows](raw-262k.csv) · [1,000,003 trial rows](raw-million.csv).

| N | law | window µs | best raw µs | raw/window [seed range] | trials faster than all 3 baselines |
|---:|:--|--:|--:|:--|--:|
| 262,144 | uniform | 114.08 | 135.46 | 1.161 [1.144, 1.253] | 46/63 |
| 262,144 | clustered | 112.84 | 141.67 | 1.274 [1.215, 1.305] | 50/63 |
| 262,144 | skew | 116.54 | 138.63 | 1.166 [1.134, 1.293] | 43/63 |
| 1,000,003 | uniform | 500.99 | 568.01 | 1.105 [1.030, 1.267] | 40/63 |
| 1,000,003 | clustered | 433.56 | 553.99 | 1.192 [1.188, 1.352] | 52/63 |
| 1,000,003 | skew | 449.01 | 513.13 | 1.143 [0.952, 1.263] | 43/63 |

The larger paired sample shows a median benefit at all six size/law
combinations but still a loss on one million-site skew seed. Bandwidth
and host load have substantial effects; this does not erase the earlier
losses or establish a consistent win.

```sh
mkdir -p repeats
for n in 262144 1000003; do
    for seed in 271828 314159 161803; do
        taskset -c 4 ./first "$n" 21 "$seed" all raw > "repeats/r${n}_${seed}.csv" || exit 1
    done
done
python3 report.py repeats/r*.csv
python3 report.py raw-*.csv  # bundled raw-only campaign
```
