# Stronger baseline: paired single and batched SIMD k-d tests

The initial Atlas and [CertifiedGrid](CERTIFIED.md) measurements compared
batched queries against a k-d tree with **SIMD across sites in each leaf**.
This campaign goes further: it also interleaves **eight independent k-d
searches** and prefetches leaves. All methods use one thread and the same
input order, squared distance, original-index tie rule and SIMD kernel.

## Why the new baseline stays exact

For a tree over n sites with leaf size b, after d balanced median splits
the smallest possible child has `floor(n / 2^d)` sites. Thus the first
possible leaf depth is `bit_width(floor(n/(b+1)))`. No path can terminate
before that. Descend that common prefix for eight queries at a time; then
finish each query with the existing exact recursion.

On the initial all-near path every inherited split-box gap is zero.
For each deferred sibling, store its index, split axis and squared gap
to the split plane. Backtrack in reverse order and reinstate that one
nonzero gap when testing a sibling. Descendants use the same accumulated
box bounds as before. Keep equality to resolve ties, and use ordinary
search on a short final batch. This preserves the per-query work counts;
it changes scheduling, not pruning.

## Reproduce

From `nearest_neighbor/`, build on the target CPU. No benchmark file or
test case contains private data.

```sh
g++ -std=c++20 -O3 -march=native -ffp-contract=off \
    -DXNN_KD_BATCH -DXNN_CERTIFIED nn.cpp -o nn-batch
./nn-batch --test
CPU=4 bash run_batch.sh ./nn-batch > /tmp/batch.csv
python3 report.py /tmp/batch.csv --target cert1-batch
python3 report.py /tmp/batch.csv --target cert1-batch --latency evicted_ns
python3 report.py /tmp/batch.csv --target cert1-batch --latency warm_cpu_ns
python3 report.py /tmp/batch.csv --target atlas4-batch
```

Change `CPU` to an available Linux logical CPU, or omit it to avoid
`taskset`. The runner flags add methods to the **benchmark** only;
`SimdKdTree::nearest_many` is always available. For the two earlier
campaigns omit `-DXNN_KD_BATCH`. This expanded suite passed 1,661,152
single and 830,576 batched brute-force comparisons with AVX-512F+VL,
AVX2, and the portable scalar implementation under UBSan.

[Raw rows](results/batch.csv) follow the [original protocol](README.md#measurement-protocol).
CPU: Xeon Platinum 8573C virtual CPU, GCC 14.2, AVX-512F+VL, one thread
on CPU 4, shared host. Each run measures the six scalar-API SIMD k-d
trees and their six batched equivalents, flat and adaptive grids, and
both Atlas and CertifiedGrid through each API: 18 rows. Each seed uses
32,768 independent queries, five shuffled, interleaved rounds with a
128 MiB cache-conditioning pass before each method, then a repeated
pass. The main three laws use seeds 937, 1009 and 2041. Stress tests
use seed 937 alone:

- `off`: 95% clustered sites with 5% uniform background, uniform queries.
- `skew30`: the same two integer square-and-floor operations as `skew`,
  using the full signed 30-bit lattice (translate after generation).
  At both sizes this meets the extra resolution condition of the
  [proposed skew query analysis](ANALYSIS.md#singular-fourth-power-skew-aligned-atlas-queries)
  for **Atlas**, not for CertifiedGrid.

For every seed and metric take the **fastest of all twelve** k-d times.
Compare each fixed grid variant to that best baseline. Summaries are
medians of per-seed ratios, not ratios of median times. Reusing the
report on the older CSVs still selects just the six k-d rows present.
No rows or unfavorable seeds are removed.

## Results

All ratios below are k-d time divided by target time; higher is better.
“Conditioned” is a full timed pass after cache conditioning, not a
guaranteed cache miss for each query. CPU is process time; other metrics
are wall time. These are **query** comparisons, excluding construction.

| N | law | warm k-d ns | warm cert1-batch ns | warm cert1-batch × [range] | warm CPU × | conditioned × | warm atlas4-batch × |
|---:|:--|--:|--:|:--|--:|--:|--:|
| 65,536 | uniform | 233.1 | 46.6 | 5.00 [4.37, 7.47] | 4.42 | 3.06 | 3.75 |
| 65,536 | clustered | 221.1 | 95.2 | 2.10 [1.95, 5.36] | 2.48 | 1.67 | 1.43 |
| 65,536 | skew | 193.3 | 72.8 | 2.81 [2.04, 4.10] | 2.51 | 2.30 | 2.28 |
| 262,144 | uniform | 287.7 | 70.8 | 4.06 [4.01, 5.92] | 3.95 | 2.62 | 3.93 |
| 262,144 | clustered | 296.0 | 109.0 | 2.68 [2.46, 2.72] | 2.69 | 1.76 | 2.02 |
| 262,144 | skew | 243.3 | 103.0 | 2.36 [2.26, 2.37] | 2.36 | 1.74 | 2.39 |
| 65,536 | off | 330.0 | 67.4 | 4.90 | 4.89 | 3.05 | 1.54 |
| 262,144 | off | 356.8 | 81.0 | 4.40 | 4.40 | 3.24 | 2.86 |
| 65,536 | skew30 | 332.5 | 74.5 | 4.46 | 2.47 | 1.58 | 1.62 |
| 262,144 | skew30 | 245.4 | 96.7 | 2.54 | 2.54 | 1.84 | 2.23 |

The fixed `cert1-batch` configuration won all 18 matched-law warm runs;
it also won both stress tests at both sizes. **Not every first pass won**:
a conditioned 262,144-site clustered run measured only 0.78×. Even
the two throughput variants are not always ordered the same way. One
warm 65,536-site clustered Atlas run measured 0.85×. Large differences
between CPU and wall times reflect contention on the shared machine;
these observations are not a bound on latency.

At 262,144 sites, the warm single-query `cert1` API also beat the fastest
k-d throughput numbers by median factors of 1.96× uniform, 1.58× clustered,
1.37× skew. That is not a comparison of individual-request tail latency.

### Cost of the faster query path

Warm campaign medians at 262,144 sites:

| law | k-d / cert1 distances | k-d / cert1 MiB | k-d / cert1 build ms | cert1 break-even | Atlas break-even |
|:--|--:|--:|--:|--:|--:|
| uniform | 128.4 / 10.8 | 4.12 / 65.16 | 67.4 / 4271.5 | 13.91M | 3.89M |
| clustered | 138.4 / 17.2 | 4.12 / 86.03 | 53.6 / 7968.5 | 42.07M | 16.04M |
| skew | 68.1 / 13.0 | 4.25 / 74.06 | 57.1 / 3126.3 | 20.43M | 10.48M |

Distances exclude SIMD padding; bytes count retained index storage,
not peak construction RSS. Break-even projects how many warm queries
against the **same immutable index** repay the measured build difference
against every k-d configuration. It is the maximum over k-d lines of
`(target_build - kd_build) / (kd_query - target_query)`, floored at zero
and rounded up in consistent units, then summarized across seeds.
This is a model, not a timed run at that many queries. For small jobs or
frequent rebuilds the k-d tree is often cheaper overall. Atlas has lower
up-front cost than CertifiedGrid here. For sustained query throughput,
CertifiedGrid was the more consistent of the two across these workloads.

These results demonstrate a measured win over the included optimized
baseline. They do not show superiority to every published method or every
k-d implementation. The [Atlas asymptotic analysis](ANALYSIS.md) does
not carry over to the separate CertifiedGrid implementation.
