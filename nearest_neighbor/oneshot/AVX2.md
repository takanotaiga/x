# AVX2: stronger checked all-distance reference

This is an additional [raw-to-first-answer](README.md) test using the
**unchanged** stripe-window kernel with AVX-512 disabled. The processor
is still the same shared Xeon Platinum 8573C host, logical CPU 4. This
does not measure an older processor. Every site and query is validated
inside the timed call. No algorithm preprocesses the data.

Alongside the general AVX2 XYZ deinterleaver and the scalar partial-distance
scan, `raw_pairs.hpp` adds another direct SIMD implementation. In each
128-bit half it reads `a = (x0,y0,z0,x1)` and `b = (z0,x1,y1,z1)`.
After subtracting the matching query axes, blend and shift to put
`(x0,z1)`, `(y0,x1)`, `(z0,y1)` into the even lanes of three vectors.
Signed 32×32→64 multiplication and addition now give complete squared
distances without a three-way general permutation. Two such halves cover
four sites. Both full-scan implementations are timed **with and without**
a 256-site prefetch, giving five no-index alternatives.

[All 1,458 trial rows](avx2.csv). Compare the same `window` to the
lowest per-seed median among the five alternatives. The table shows
medians across seeds and ranges of within-seed wall-time ratios. The last
column counts individual trials where `window` beat **all five** alternatives.

| N | law | window µs | best direct µs | direct/window [range] | trials won |
|---:|:--|--:|--:|:--|--:|
| 65,536 | uniform | 38.14 | 61.72 | 1.588 [1.305, 1.618] | 22/27 |
| 65,536 | clustered | 33.95 | 60.66 | 1.787 [1.469, 1.816] | 25/27 |
| 65,536 | skew | 36.58 | 61.31 | 1.646 [1.447, 1.694] | 25/27 |
| 262,144 | uniform | 138.38 | 241.83 | 1.762 [1.733, 1.794] | 22/27 |
| 262,144 | clustered | 134.26 | 257.68 | 1.842 [1.785, 2.085] | 24/27 |
| 262,144 | skew | 131.80 | 263.16 | 1.981 [1.931, 2.100] | 24/27 |
| 1,000,003 | uniform | 559.02 | 1,013.66 | 1.749 [1.559, 1.881] | 25/27 |
| 1,000,003 | clustered | 509.38 | 988.72 | 1.941 [1.894, 2.092] | 26/27 |
| 1,000,003 | skew | 532.24 | 960.02 | 1.804 [1.719, 1.834] | 26/27 |

All 27 seed/size/law medians favored the stripe scan. Individual first
passes still varied. These numbers **must not be substituted** for the
stronger AVX-512 reference on machines with that ISA. Both versions read
all n points; neither has a sublinear raw-input bound.

```sh
g++ -std=c++20 -O3 -mavx2 -mno-avx512f -I.. check.cpp -o check2
./check2
g++ -std=c++20 -O3 -mavx2 -mno-avx512f -I.. bench.cpp -o first2
mkdir -p pairresults
for n in 65536 262144 1000003; do
    for seed in 271828 314159 161803; do
        taskset -c 4 ./first2 "$n" 9 "$seed" all raw > "pairresults/r${n}_${seed}.csv" || exit 1
    done
done
python3 report.py pairresults/r*.csv
python3 report.py avx2.csv --metric warm_ns  # bundled repeated-query results
```

On other machines select an available CPU. The AVX2 runner automatically
includes the extra `pairs` and `pairs-pf` rows. Both passed the 79,280-case
brute-force suite, including rejection of invalid coordinates after
zero-distance matches.
