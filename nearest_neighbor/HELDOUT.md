# Held-out sizes, seeds and AVX2

After the [batched k-d comparison](BATCH.md), hold all index parameters
fixed and change N, query count and seed to test non-power-of-two sizes
and non-multiple query tails. These runs are on the same shared Xeon
Platinum 8573C as the main campaign, not an independent machine. Each
size uses **one new seed**, five randomized rounds on logical CPU 4,
32,771 independent queries, all 18 methods, and the same exact answers.
The 100,003-site run also checks the AVX2 backend on the same host.
Do not treat these as multiple seed replicates or results on an older CPU.

[Raw rows](results/heldout.csv). Ratios compare the best of all 12 SIMD
k-d configurations to the specified method. Each configuration uses
the median of its five wall times per query. Higher is better.

| N | ISA | law | warm k-d ns | warm cert1-batch ns | warm cert1 × | conditioned cert1 × | warm Atlas × |
|---:|:--|:--|--:|--:|--:|--:|--:|
| 100,003 | AVX-512 | uniform | 282.1 | 55.3 | 5.10 | 3.73 | 4.15 |
| 100,003 | AVX-512 | clustered | 276.6 | 94.0 | 2.94 | 2.24 | 1.92 |
| 100,003 | AVX-512 | skew | 217.9 | 80.1 | 2.72 | 2.30 | 2.26 |
| 100,003 | AVX2 | uniform | 295.6 | 68.7 | 4.30 | 3.58 | 3.20 |
| 100,003 | AVX2 | clustered | 269.7 | 79.6 | 3.39 | 2.09 | 1.81 |
| 100,003 | AVX2 | skew | 273.1 | 86.9 | 3.14 | 2.27 | 2.64 |
| 1,000,003 | AVX-512 | uniform | 378.8 | 116.1 | 3.26 | 3.24 | 3.39 |
| 1,000,003 | AVX-512 | clustered | 395.2 | 153.7 | 2.57 | 0.63 | 2.48 |
| 1,000,003 | AVX-512 | skew | 402.2 | 150.6 | 2.67 | 1.22 | 2.48 |

Both grid ratios use the batched API. The **first pass after cache
conditioning lost** to the k-d tree on the million-site clustered case.
At one million sites CertifiedGrid also required 186–297 MiB and 8.6–13.7 s
to construct, versus 16.5–17 MiB and 0.19–0.27 s for the fastest warm
k-d configurations. Extrapolated break-even is 32–56 million warm queries
for CertifiedGrid, 13–25 million for Atlas. These are high-throughput
static-index tests, not wins for small query-to-build ratios.

```sh
# From nearest_neighbor/ on a host with AVX-512F+VL and AVX2. Choose a free CPU.
g++ -std=c++20 -O3 -march=native -ffp-contract=off -DXNN_CERTIFIED -DXNN_KD_BATCH nn.cpp -o fresh512
g++ -std=c++20 -O3 -mavx2 -mno-avx512f -ffp-contract=off -DXNN_CERTIFIED -DXNN_KD_BATCH nn.cpp -o fresh256
for name in fresh512 fresh256; do
    taskset -c 4 "./$name" --test
    taskset -c 4 "./$name" 100003 32771 5 314159 > "${name}_odd.csv"
done
taskset -c 4 ./fresh512 1000003 32771 5 271828 > fresh512_million.csv
awk 'FNR>1 || NR==1' fresh512_odd.csv fresh256_odd.csv fresh512_million.csv > heldout.csv
python3 report.py heldout.csv --target cert1-batch
python3 report.py heldout.csv --target cert1-batch --latency evicted_ns
python3 report.py heldout.csv --target atlas4-batch
```
