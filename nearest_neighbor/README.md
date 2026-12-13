# FacetGrid / Atlas: exact static 3-D nearest neighbor

Start with the [expanded comparison](BATCH.md): twelve SIMD k-d
configurations including batched descent, plus [CertifiedGrid](CERTIFIED.md).
The original campaign below is preserved for context.

`exact_nn.hpp` is a header-only C++20 index for single nearest neighbors.
It handles **signed 30-bit integer triples**, not rounded arbitrary reals.
Each answer is the lexicographic minimum of (squared Euclidean distance,
zero-based input index), including duplicate points and equidistant ties.
The index supports up to 2^29 input points, subject to memory and checked
internal array limits. Queries on an empty index return `{INT64_MAX, UINT32_MAX}`.
Out-of-domain coordinates throw `std::out_of_range`.

```cpp
#include "exact_nn.hpp"
#include <cassert>

int main() {
    std::vector<xnn::Point> points{{-3,0,0}, {3,0,0}, {0,4,0}};
    xnn::FacetGrid atlas(points, 4, true);  // load, enable certificates
    auto hit = atlas.nearest({0,0,0});
    assert(hit.id == 0 && hit.d2 == 9);

    std::vector<xnn::Point> queries{{0,0,0}, {1,0,0}};
    std::vector<xnn::Hit> hits(queries.size());
    atlas.nearest_many(queries.data(), queries.size(), hits.data());
    assert(hits[1].id == 1 && hits[1].d2 == 4);
}
```

The input can be released after construction. Batch queries are independent
and answered in order on **one CPU thread**. Provide distinct input and
output buffers, sized for the full batch.

## What's different

- `flat8` is a single regular grid; `facet8` adds direct-addressed finer
  grids to dense buckets. Both check exact distances to cell intervals
  while expanding from the query, with a seven-neighbor shortcut when
  the radius fits half a pitch. A candidate outside the home cell can win.
- `atlas4` aligns children to whole parent cells. At construction it collects
  sites across directory boundaries for each terminal cell and builds a
  strictly certified candidate packet. Squared-distance differences are
  affine, so one minimizing corner per candidate–witness pair can prove a
  candidate loses **everywhere** in the cell. A conservative cutoff covers
  all omitted sites. Equality, an incomplete certificate, and exterior
  queries always permit exact grid fallback. `atlas4-batch` interleaves 32
  lookups and prefetches their packets; it uses the same index and tie rules.
- `kd8` through `kd256` are a balanced median k-d tree with six leaf sizes,
  widest-axis splits, compact nodes, near-first search and accumulated
  split-box bounds. Both approaches share the **same SIMD distance and
  tie-breaking kernels**: AVX-512F+VL, AVX2, or portable scalar C++ selected
  at compile time. This is a local implementation, not an assertion about
  every available library or k-d tree batching strategy.

[Analysis and prior art](ANALYSIS.md) gives the exactness argument, the
distribution assumptions for linear expected build/space and constant
expected query work, and counterexamples. A fixed-leaf median k-d tree has
a logarithmic minimum descent. This **does not** break the known constant
expected bound for uniform-grid 1-NN; returning an answer already costs Ω(1).
The separate proposed quartic-skew bound assumes a growing resolution
`W ≥ n^(5/3)`. The actual 26-bit benchmark at both 65,536 and 262,144
sites falls below that threshold: its skew query results are empirical.
The speedup below is not a universal complexity or hardware record.

## Build and verify

Run from `nearest_neighbor/`. No data downloads or third-party libraries.

```sh
g++ -std=c++20 -O3 -march=native nn.cpp -o nn
./nn --test
./nn 16384 8192 2 937 uniform  # smoke benchmark
# Portable scalar test with undefined-behavior checks:
g++ -std=c++20 -O2 -fsanitize=undefined -fno-sanitize-recover=all nn.cpp -o nn-check
./nn-check --test
# On an AVX2 host:
g++ -std=c++20 -O3 -mavx2 -mno-avx512f nn.cpp -o nn-avx2
./nn-avx2 --test
```

The initial Atlas suite checked 1,203,358 single and 416,547 batch results
against independent exhaustive search, including empty sets, extreme coordinates,
coincident points, outside queries, exhaustive lattice ties, planes, lines,
uniform, clustered and power-law data. It passed on all three paths above.

## Measurement protocol

`./nn [N [queries [repetitions [seed [distribution]]]]]` prints CSV. With no
distribution it runs all three matching laws below. The generators draw
independent sites and queries with the same seeded engine and cluster centers:

- **uniform**: 26 random bits per axis centered on zero.
- **clustered**: 95% mixture of 16 clusters at four scales, 5% uniform
  background. Per-axis cluster offsets are sums of six independent uniform
  coordinates divided by 32, 64, 128 or 256 and truncated toward zero.
- **skew**: independent quartic coordinates; start with `v` uniform on
  `[0,2^26)`, apply `floor(v²/2^26)` **twice**. This law concentrates near zero.
- **off** (explicit): clustered sites and uniform queries.
- **skew30** (explicit): same as skew on a 30-bit lattice translated by −2^29.

The benchmark checks the first 64 queries against exhaustive search
(all when N × queries ≤ 2,000,000), then compares **all** output distances
and IDs on every pass to the validated k-d results. Query order is unchanged.
For each repeat, shuffle method order, touch 128 MiB before each method,
time the resulting first pass, then time a repeated batch after validation.
`evicted_ns` is a *pass after cache conditioning*, not a guaranteed hardware
flush or cold latency for every query. `warm_ns` is the repeated pass. Both
are medians of wall time per query, with corresponding single-process CPU
times also recorded. The build is measured separately once per index;
order, machine load and allocator state can influence build times.

`bytes` counts retained vector capacities, excluding the small index object,
construction scratch, input and result arrays. `nodes_q`, `cells_q`,
`points_q`, `lanes_q` and `fallback` count per-query directory/k-d visits,
examined cells, logical candidate distances, padded lanes and the fraction
of queries that fall back. These come from a separate instrumented traversal;
for Atlas batch the logical work is measured through the single-query path,
not as a count of prefetches. They are not interchangeable cost units.

Reproduce the [initial interleaved campaign](results/bench.csv)
(benchmark and dataset as above; no code-generation requirements beyond C++20):

```sh
# On Linux; replace 6 with an available logical CPU or omit taskset.
for n in 65536 262144; do
    for seed in 937 1009 2041; do
        taskset -c 6 ./nn "$n" 32768 5 "$seed" > "n${n}_s${seed}.csv" || exit 1
    done
done
taskset -c 6 ./nn 262144 32768 5 937 off > off.csv
# Python 3 standard library is optional and used only for reporting:
python3 report.py n*_s*.csv off.csv
python3 report.py --target atlas4            # bundled results, single query
python3 report.py --latency evicted_ns        # bundled results, conditioned
python3 report.py --latency warm_cpu_ns
```

## Initial measurements and limits

Intel Xeon Platinum 8573C virtual CPU, GCC 14.2, `-O3 -march=native`,
AVX-512F+VL, one thread pinned to logical CPU 6 on a **shared, busy host**.
For each seed select the lowest median time among all six k-d leaf sizes,
then divide that by the fixed Atlas time. The table gives medians of these
**per-seed ratios**, not ratios of medians. Ranges show all three seeds.
Times are warm wall nanoseconds per query. Ratios below 1 are losses.

| N | law | best k-d ns | Atlas batch ns | warm batch × [range] | conditioned batch × | warm single × |
|---:|:--|--:|--:|:--|--:|--:|
| 65,536 | uniform | 349.7 | 77.2 | 4.31 [2.91, 4.53] | 3.86 | 1.63 |
| 65,536 | clustered | 396.2 | 351.6 | 1.43 [0.44, 1.78] | 0.41 | 0.71 |
| 65,536 | skew | 405.6 | 112.4 | 3.61 [3.33, 3.67] | 2.30 | 2.57 |
| 262,144 | uniform | 452.9 | 87.0 | 5.20 [4.38, 5.46] | 4.16 | 2.34 |
| 262,144 | clustered | 502.2 | 166.0 | 3.08 [2.68, 5.17] | 1.98 | 1.55 |
| 262,144 | skew | 371.2 | 98.2 | 3.78 [3.38, 4.94] | 2.54 | 1.79 |
| 262,144 | off (seed 937 only) | 506.6 | 225.1 | 2.25 | 3.00 | 2.56 |

At 262,144 sites, warm throughput improved but **construction was much more
expensive**. Medians across the three seeds in the matching-law runs:

| law | k-d / Atlas distances per query | k-d / Atlas MiB | k-d / Atlas build ms | Atlas fallback | warm break-even |
|:--|--:|--:|--:|--:|--:|
| uniform | 128.4 / 34.0 | 4.12 / 49.34 | 57.9 / 820.8 | 0.1% | 2.16M queries |
| clustered | 241.2 / 30.4 | 4.06 / 68.72 | 74.9 / 1858.9 | 2.6% | 6.03M queries |
| skew | 201.8 / 23.9 | 4.06 / 60.92 | 57.8 / 1406.9 | 0.9% | 5.47M queries |

Break-even projects when Atlas build + warm batch time beats *all six*
k-d build + query time lines; it is not an end-to-end timing at that query
count. For one-off searches or frequent rebuilds, prefer the cheaper index.
The smaller clustered case **did not reliably beat the k-d tree** and incurs
large variance even in process CPU time. No observations were discarded.
Recheck these results on an isolated target machine before adopting them.
