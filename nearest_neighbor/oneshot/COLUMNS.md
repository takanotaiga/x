# Rivet: one exact query on native XYZ columns

This **separate API** takes three already existing contiguous arrays of
signed 32-bit coordinates. No coordinate is invalid. Column lengths are
checked inside every timed solver, but there is no need to read a secondary
column just to validate the values. This is not the
[12-byte interleaved AoS benchmark](CROSS.md): **if the input is AoS,
splitting it first is additional work**, not included here. This result
does not establish a faster first answer from an interleaved array.

```cpp
#include "columns.hpp"
std::vector<std::int32_t> x{INT32_MIN, 1}, y{1, 2}, z{2, 3};
xnn::columns::View points{x,y,z};
auto hit = xnn::columns::nearest(points, {0,2,3});
// hit.id == 1; hit.high == 0; hit.low == 1
```

No index, heap allocation or permanent packing. Both sites and query
accept the full signed-32 range here, unlike the separate signed-30
static index. Maximum length 2²⁹. The mathematical squared distance is
`high * 2^64 + low` (up to 66 bits); compare `high`, `low`, then original
zero-based ID. Empty input returns `id == xnn::none`. The library uses
C++20, with AVX-512, AVX2 or portable scalar code selected at compile
time. The independent benchmark oracle uses GCC/Clang `__int128`.

## Screening and exactness

1. Compute full distances to the first 64 sites or the whole input when
   shorter. For the current integer radius R, count how many prefix values
   on each axis lie in [q−R,q+R]. Order axes from least to most hits.
   This estimate affects memory traffic only, not correctness. Peel up to
   15 additional points so sparsely read secondary blocks start aligned.
2. Read the first chosen coordinate in SIMD blocks. Store the index and
   bitmask of nonempty blocks in a fixed 128-slot queue, and prefetch the
   corresponding secondary blocks. The next slot is written unconditionally
   but the queue advances only on a nonzero mask. Empty masks issue a hint
   for the already seeded first line rather than fetching new secondary
   data. The first column has a 2,048-coordinate lookahead.
3. For queued blocks intersect the first mask with the exact secondary
   interval mask. Fetch the last coordinate and compute the complete
   squared distance only for survivors. Retighten the radius after each
   queue, not after every lane. A stale wider radius can only admit
   additional candidates. Finish the short tail with exact distances.
4. Each signed-32 difference fits in signed 64 bits. Its square is at
   most (2³²−1)² and is computed with unsigned arithmetic. Two carry
   bits recover the exact high part of the sum. When the incumbent high
   word is nonzero the interval covers the full axis. Otherwise correct
   the floating-point square-root estimate by comparing exact integer
   squares, guarding the 2³² boundary. Clip both endpoints in 64 bits.
   After subtracting the lower endpoint modulo 2³², an unsigned comparison
   to the interval width includes every possible tie, even across zero.
   A candidate excluded on either tested coordinate has strictly greater
   distance than an already examined site.

Total work is **Θ(n)** with O(1) auxiliary space: one coordinate of every
site is read. These are savings on later loads, not a sublinear first-query
claim. For example, on a one-dimensional line or near-duplicate data
the screen may pass most of the input.

### An expected-work model for loads after the first coordinate

Let W be the width of each lattice axis. Under the same independent site
and query models as [the record argument](WORK.md), the expected counts
of secondary coordinates tested and of complete distances satisfy:

| model | secondary coordinates | complete distances |
|:--|:--|:--|
| uniform or bounded-density mixture | O(n^(2/3) + n/W + 1) | O(n^(1/3) + n/W² + 1) |
| discrete independent quartic axes | O(n^(5/6) + n/√W + 1) | O(n^(2/3) + n/W + 1) |

To see this, fix a prefix of length t and let D be its minimum Euclidean
distance to q. The next sites are independent of that prefix given q.
For u≥64 and u≤W, uniformly over queries in the support,

```
Pr(D > u | q) ≤ exp(−c t (u/W)^3).
```

This follows from a lattice subcube inside the ball; in the quartic case
the bounded seven-site coupling to W T⁴ for T uniform on [0,1) and the
density lower bound 1/(4W) give the same estimate. For a new site and
query, the probability of being within u on k fixed coordinates is
O((u/W)^(αk)) for k=1,2, with α=1 for the bounded-density model and
α=1/2 for quartic. The first case follows by projection and counting.
For quartic, replace two discrete coordinates by W T⁴ and W S⁴, enlarging
u by 14. Both being within O(u) of zero has probability O(√(u/W)).
Otherwise integrate a constant times
`u W^(-1/2) x^(-3/2)` from a constant multiple of u to W, giving the
same order. Different axes are independent for this law.

Take s=max(64,W t^(-1/3)). Use the projection estimate at s when D≤s.
For each shell with 2^j s < D ≤ 2^(j+1) s, condition on q. Multiply
the **uniform** tail bound at its lower end by the conditional projection
probability at its upper end, then average over q. Above W use the
tail at W; D never exceeds √3 W. The geometric growth of the projection
bound is dominated by the exponential tail in 8^j. A union over all
possible choices of axes handles the adaptive order, and a union over
the fixed SIMD width handles a whole secondary block being fetched for
one lane. Thus the expected fraction is O((s/W)^(αk)). Summing over
fixed-size waves yields the table; seed, alignment peel and tail are
bounded constants. Conditioning on the chosen prefix length is not
needed: the peel length and first two axes depend on the seed and
alignment, so union-bound over their constant many possibilities for
each wave. These bounds are distributional models, not new lower bounds
or statements about every pseudorandom sequence.

## Reproduction and comparison

From `nearest_neighbor/oneshot/`:

```sh
g++ -std=c++20 -O3 -march=native -I.. col.cpp -o col
./col                           # 128-bit oracle and rejection tests
./col 8193 2 937 > smoke.csv
mkdir -p measured-columns
for seed in 543883 370207 819931; do
    for n in 262144 1000003; do
        taskset -c 4 ./col "$n" 11 "$seed" > "measured-columns/n${n}_s${seed}.csv" || exit 1
    done
done
python3 column_report.py measured-columns/*.csv
python3 column_report.py column-results/*.csv  # bundled run
```

Use an available logical CPU or omit `taskset`. The check passed 19,435
queries per kernel, including extreme coordinates, two-carry sums, unequal
length rejection, exact tie IDs, large integer radii and all 256 pairs
of independent alignment offsets for the first two input arrays.
Portable, AVX2 and AVX-512 builds also passed ASan+UBSan with leak
detection disabled. The timed data use the same three [generator
laws](../README.md#measurement-protocol) as before, not a uniform draw
over the entire int32 domain. Each point is generated directly into
its three columns; no method gets a different layout.

[Held-out rows](column-results/), GCC 14.2, shared Xeon Platinum 8573C,
one thread on CPU 4, native AVX-512F+VL. Two development seeds (217003,
391361) informed the fixed profile above. The three seeds in the recipe
were held out. Trial order is shuffled. Touch a separate 128 MiB eviction
buffer before each method, time a single first answer, then 16 independent
queries on the same vector. Every measured answer (47,124 including
repeats) was checked against exhaustive 128-bit arithmetic. No method
receives a post hoc win by choosing its fastest settings per workload.

- **Full:** checked length, all three exact SIMD squares, both carries,
  no prefetch or lookahead 512, 1,024 or 2,048.
- **Controls:** the four full scans, scalar partial distance, two SIMD
  three-window intersections (`cube512`, `cube1024`), two x-axis SIMD
  filters followed by scalar y checks (`slab`, `slab-pf`), immediate
  two-stage SIMD (`two`) and immediate SIMD with prefix axis selection
  (`adaptive`). These 11 include deliberately strong partial-distance
  variants sharing implementation with the candidate.
- **All others:** the same 11, plus two close component variants:
  `fixed` uses the aligned, compacting queue with fixed XYZ order;
  `branched` chooses axes but appends and prefetches only on an explicit
  nonempty mask branch. Neither is silently omitted from the strict
  comparison.

For each seed compute the median time per method, divide the fastest
baseline median in a set by the Rivet median, then summarize across seeds.
Above one favors Rivet. Brackets are seed ranges. Win counts are **paired
individual trials** beating every method in that set. CPU and warm ratios
use the 11 controls. Logical values tested do not count explicit prefetch
hints, rereading the prefix to choose axes, or rereading passing x/y
coordinates to form the full distance. They are not hardware traffic
measurements.

| N | law | Rivet µs | full × | controls × [range] | all others × [range] | controls beaten | all beaten |
|--:|:--|--:|--:|--:|--:|--:|--:|
| 262144 | clustered | 65.66 | 2.859 | 1.279 [1.119, 1.346] | 0.911 [0.895, 0.959] | 21/33 | 6/33 |
| 262144 | skew | 66.83 | 2.574 | 1.402 [1.358, 1.703] | 0.997 [0.937, 1.138] | 26/33 | 15/33 |
| 262144 | uniform | 74.99 | 2.611 | 1.298 [1.286, 1.314] | 0.964 [0.957, 1.012] | 27/33 | 13/33 |
| 1000003 | clustered | 217.69 | 3.197 | 1.252 [1.090, 1.330] | 1.002 [0.942, 1.199] | 21/33 | 9/33 |
| 1000003 | skew | 223.33 | 3.209 | 1.701 [1.386, 1.916] | 0.971 [0.877, 1.043] | 22/33 | 10/33 |
| 1000003 | uniform | 259.90 | 2.779 | 1.652 [1.560, 1.661] | 0.979 [0.882, 1.001] | 30/33 | 11/33 |

| N | law | second-axis values | full distances | first CPU × | warm wall × | vs fixed × | vs branched × |
|--:|:--|--:|--:|--:|--:|--:|--:|
| 262144 | clustered | 17392 | 212 | 1.328 | 1.557 | 0.955 | 0.965 |
| 262144 | skew | 24416 | 202 | 1.375 | 1.634 | 1.194 | 0.997 |
| 262144 | uniform | 83280 | 439 | 1.291 | 1.485 | 0.964 | 1.681 |
| 1000003 | clustered | 36371 | 246 | 1.249 | 1.346 | 1.204 | 1.002 |
| 1000003 | skew | 40963 | 269 | 1.681 | 1.698 | 1.121 | 0.971 |
| 1000003 | uniform | 207971 | 496 | 1.644 | 1.490 | 0.979 | 1.578 |

Rivet won all 18 held-out seed medians against the 11 controls on this
host. The sparse-queue family is the main benefit: when the two close
variants are included, **Rivet itself lost five of six size/law group
medians**. This is evidence for the family on native columns, not a
universal fastest method, an improvement for interleaved input, or proof
of asymptotic superiority over known approaches.
