# Sharing one incumbent: how much work can it save?

**No deployment change.** The [raw shard scan](PARALLEL.md) starts
each of P workers with the first 32 sites of its own shard. An alternative
is to take the exact best (distance², original ID) across those same 32P
sites **once** on the caller, then start each worker after its prefix
with that immutable incumbent. This moves seed work onto the serial
path, not outside the call. There is no further synchronization of bounds.

At P=2 and 1,000,003 sites this saved a median of just **8, 16 and 16**
full distances on clustered, quartic-skew and uniform data respectively.
Even the largest per-trial saving at that size and P was 164. The median
number of envelope updates saved was zero on all three laws. This does
not address the cost of validating and reading all 12N bytes of raw XYZ
payload. Extra communication or a new parallel default is not justified
by these counts.

## Why this comparison is exact

Use identical disjoint shard boundaries and the same [stream8](STREAM8.md)
group order, within each shard, for both traces. Both account for the
same prefix sites exactly once. Before every subsequent group, the
shared trace's incumbent is the minimum of the ordinary local incumbent
and the fixed global prefix winner. Its closed radius is no larger.
A stripe surviving the tighter window must survive the larger window:
each axis still passes in at least one of its four blocks. The tighter
window cannot discard any improving or equal-distance point. Testing
all retained sites and breaking ties by **original** ID therefore
preserves the minimum relation by induction. The same reasoning holds
for the 16-site residual blocks; the scalar tail is always evaluated.
A strict distance-bound update in the shared trace also requires one
in the local trace. This is a per-input non-increase in full evaluations
and updates, **not** a guarantee of lower total time or fewer raw reads.

## Reproduce

[Independent scalar replay](shared_prefix_counts.cpp) of the AVX-512
schedule, not a multicore timer. P here is the simulated shard count.
The input generator and queries match the parallel campaign. Every
answer is checked against exhaustive search including ID, and both paths
must account for every input and satisfy the work inequalities. With
AVX-512 enabled the local trace is also checked shard by shard against
the published vector kernel. From `nearest_neighbor/oneshot/`:

```sh
g++ -I.. -std=c++20 -O3 -march=native shared_prefix_counts.cpp -o counts
./counts > measured.csv
cmp measured.csv shared-prefix-work.csv
python3 shared_prefix_report.py measured.csv
```

[252 paired rows](shared-prefix-work.csv): three seeds × seven queries
per row of the summary. Columns are medians except maximum savings and
strict-win counts. Differences and fractions are computed per pair before
aggregation; e.g. median(local − shared) need not equal the difference
of the two medians. Full means full 3D squared-distance evaluations,
including all prefixes and scalar tails. Updates count only strict
decreases in the squared bound at vector-group boundaries. Strict counts
pairs with fewer full evaluations.

| P | N | law | full local | full shared | saved | saved % | max saved | fewer updates | strict |
|--:|--:|:--|--:|--:|--:|--:|--:|--:|--:|
| 2 | 262144 | clustered | 248 | 244 | 8 | 3.2% | 60 | 0 | 18/21 |
| 2 | 262144 | skew | 752 | 712 | 24 | 3.3% | 240 | 1 | 21/21 |
| 2 | 262144 | uniform | 1056 | 1020 | 16 | 2.0% | 272 | 1 | 19/21 |
| 2 | 1000003 | clustered | 355 | 327 | 8 | 1.7% | 76 | 0 | 16/21 |
| 2 | 1000003 | skew | 1167 | 1159 | 16 | 1.0% | 84 | 0 | 19/21 |
| 2 | 1000003 | uniform | 1435 | 1391 | 16 | 1.0% | 164 | 0 | 18/21 |
| 4 | 262144 | clustered | 524 | 460 | 40 | 7.8% | 180 | 2 | 21/21 |
| 4 | 262144 | skew | 1400 | 1272 | 112 | 10.1% | 440 | 5 | 21/21 |
| 4 | 262144 | uniform | 2084 | 1824 | 112 | 5.4% | 696 | 4 | 21/21 |
| 4 | 1000003 | clustered | 611 | 547 | 56 | 8.1% | 208 | 2 | 20/21 |
| 4 | 1000003 | skew | 1955 | 1919 | 80 | 3.9% | 364 | 2 | 21/21 |
| 4 | 1000003 | uniform | 2707 | 2499 | 112 | 4.3% | 308 | 3 | 21/21 |
