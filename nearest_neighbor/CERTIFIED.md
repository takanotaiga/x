# CertifiedGrid: pruning possible winners at build time

This optional index is for **many exact queries against an unchanged point set**.
Unlike Atlas, it attempts to certify an entire cell without a query-time
radius test. Its price is a substantially more expensive construction, a
second spatial index, and many copies of some sites. The bounded-density
and skew results in [ANALYSIS.md](ANALYSIS.md) for other indices do **not**
automatically apply to this one.

## Reproduce

From the `nearest_neighbor` directory on Linux, choose one available CPU:

```sh
g++ -std=c++20 -O3 -march=native -ffp-contract=off -DXNN_CERTIFIED nn.cpp -o /tmp/nn-cert
/tmp/nn-cert --test
cpu=4
(
  for n in 65536 262144; do
    for seed in 937 1009 2041; do
      taskset -c "$cpu" /tmp/nn-cert "$n" 32768 5 "$seed"
    done
    taskset -c "$cpu" /tmp/nn-cert "$n" 32768 5 937 off
  done
) | awk 'NR==1 || !/^distribution,/' > /tmp/certified.csv
python3 report.py /tmp/certified.csv --target cert1
python3 report.py /tmp/certified.csv --target cert1-batch
python3 report.py /tmp/certified.csv --target cert1 --latency evicted_ns
```

`#include "certified_grid.hpp"` provides `xnn::CertifiedGrid(points, 1)`.
The switch is only for the runner; the header can be used without it.
Use `nearest(q)` for a single query or `nearest_many(q, count, out)`
with non-overlapping arrays for independent requests. The latter
prefetches groups of up to 32 and preserves input order. The input and
result contract is the same as for `SimdKdTree`: signed 30-bit triples,
minimum exact squared Euclidean distance, ties by lowest input index.

## Why the certificate is sufficient

1. Partition the inclusive data box into cubic root cells, clipping the
   last cell along each axis. Choose a pitch of the form `2^k` or
   `3·2^k`. A dense cell can jump to a subdirectory with a power-of-two
   pitch dividing its parent pitch; the next coordinates are bit slices
   of the displacement in the root cell. This partitions **query space**:
   sites outside the cell can and often do win in it.
2. Visit a temporary median hierarchy over **all** sites. Let `w` be any
   input site. For a node with enclosing box `B`, reject it only if the
   maximum of `|q-w|² - dist(q,B)²` on the query cell is negative. This
   is an upper bound on the advantage of each site in the node over
   `w`. The expression is separable by axis. Each term is a maximum
   of affine functions (one per possible coordinate of a site in B),
   hence convex; evaluate its two endpoints and sum the three maxima.
   The witness changes as sites closer to the center are found; earlier
   rejections still used real competitors.
3. For candidate `p`, competitor `w`, define
   `A(q) = |q-w|² - |q-p|² - [id(p) > id(w)]`. A winner must satisfy
   `A(q) >= 0`; the one-unit correction is exact for integer distances.
   This is an affine function with coefficients `2(p-w)`. Its maximum
   on a box occurs at the corner favoring p. If that maximum is
   negative, p loses everywhere. This is **not** the invalid heuristic
   of keeping just the eight corner winners.
4. Tighten the possible winning box for each p across competitors. If
   the maximum slack is `s >= 0`, moving away from its maximizing
   corner along axis j by more than `floor(s / |2(p_j-w_j)|)` steps
   cannot win even with the other two coordinates optimally placed.
   Skip zero slopes. Intersect these axis bounds, then test the next
   competitor against the smaller box. By induction, no true winning
   query is removed, even if some rejected witness is itself dominated.
   This relaxation can leave false positives. The final SIMD scan
   compares all survivors using full coordinates, never quantized ones.
5. If construction runs out of budget (4,096 node visits, 256 provisional
   sites, or 96 final sites per cell), discard that **entire** incomplete
   list. Outside the data box or on any uncached cell, run the exact
   SIMD k-d tree. The same tree handles empty input. All distance
   differences, products and the added tie unit fit in signed 64 bits.

## Cost and limits

The total directory is capped at `4n+64` entries; each terminal list has
bounded length. The retained space is O(n), with a large constant. Let D
be the descent depth, at most 30 refinements here since child pitches
shrink by at least two. The two median builds take O(n log n) on average
with average-linear median selection. Bucketing costs O(n(1+D)) and the
per-cell work is capped. Temporary building storage includes another
hierarchy, sorting and bucketing arrays; the runner reports **resident
index capacity**, not peak RSS or allocator overhead.

A hit takes O(1+D) directory work and at most 96 point comparisons.
A miss additionally pays for a k-d query, O(n) worst case. No
distribution-free sublinear guarantee or prior-art claim is intended.
[ANALYSIS.md](ANALYSIS.md) discusses earlier voxel candidate lists and
constant expected query time for uniform data. Here the objective is to
reduce measured work and latency, not to claim a new asymptotic record.

## Single-core experiment

[Raw data](results/certified.csv) use GCC 14.2, x86-64 Xeon Platinum
8573C (AVX-512F+VL path), one pinned thread on a **shared** machine,
32,768 independent queries per configuration. For each seed, five rounds
randomize order across methods. Each round includes a pass after touching
128 MiB of other memory (not a hardware flush), then a warm pass over the
same queries. The k-d comparator is the **fastest** measured bucket from
8, 16, 32, 64, 128, 256 for that seed and metric. All indices share the
same vector distance and ID-reduction kernel. Every benchmark result is
checked against the common k-d result, itself checked against brute force
for the first 64 queries. The separate `--test` suite compares both APIs
to brute force on small, degenerate, extreme-coordinate and tie-heavy cases.

Medians are over seeds 937, 1009 and 2041 except `off` (937 only).
`off` uses uniform queries on the clustered set, which still has 5% uniform
background. It tests a **distribution shift**, not exclusively exterior
queries. True outside-box queries always run the k-d fallback.

**Warm** is one `nearest` at a time on the same query stream as k-d.
**Evict** is the single-query speedup after cache conditioning. **Batch**
is throughput per query with prefetching, not isolated latency; the k-d
implementation does not use a cross-query prefetch pipeline. The ratios
are medians of paired ratios, not quotients of the displayed medians.
**M q** estimates the warm single-query count in millions needed to
amortize the build versus all six k-d configurations, assuming the
measured rates persist. Fallback percentages round to 0.1 percentage
point. MiB and build time include the retained k-d fallback.

| Sites | Input | k-d ns | Warm ns | Warm × | Evict × | Batch ns | Batch × | Sites tested/q | Fallback | Build ms | MiB | M q |
|---:|:---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
