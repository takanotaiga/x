# Exact XYZ search when the caller already guarantees finite binary32 sites

**Different input contract.** Use this opt-in path only when every site
value in all three native columns is **already known to be finite**.
It does not check sites for NaNs or infinities, including values it never
loads. Results on inputs violating that precondition are unspecified.
There is no implicit conversion, packing or pre-validation. If establishing
finiteness would require another pass, use the [checked API](BINARY32.md);
that pass would be additional work. The checked API remains unchanged.
This is not an interleaved/AoS result.

```cpp
#include "trusted32.hpp"
std::array<float,2> x{1,1}, y{0x1p-30f,0}, z{0,0};
xnn::binary32::trusted::Counts work;
auto h = xnn::binary32::trusted::nearest_assuming_finite(
    {x,y,z}, {0,0,0}, &work);
// h.id == 1 even though both direct float and double squared sums tie.
```

All candidates and controls still validate query finiteness, equal lengths
and the 2²⁹-site cap. They return the lowest original ID on ties and the
exact nine-word squared distance in units of 2⁻²⁹⁸. They share the
[estimate and integer comparison proof](BINARY32.md). Under non-nearest
rounding, excess evaluation precision or x86 FTZ/DAZ, each falls back to
an exact integer pass with no site validity test. Strict binary32/binary64,
default masked exceptions, no fast-math. All timings require the default
floating environment.

## Sparse secondary reads

1. Evaluate the first 64 sites or all if shorter. With the current
   conservative radius R, count prefix hits on each coordinate. Choose
   the two sparsest axes A, B, breaking count ties by axis index. All
   three coordinates of up to 15 more sites are evaluated to align the
   next B block to 64 bytes. This setup is **inside** the query.
2. Scan A in waves of 128 SIMD blocks, prefetching A 2048 positions
   ahead when in range. A block has 16 lanes on AVX-512, 8 on AVX2.
   Store its position and mask in a fixed local queue but advance the
   cursor only on a nonempty mask. Hint only that block of B for a hit;
   on a miss hint the first, already seeded B line.
3. For queued positions, intersect the A mask with the B block's
   interval test. Only for survivors form the complete estimate from
   the original XYZ columns, in original axis order. Recompute bounds
   between waves after a winner change. Visit the remaining short tail
   exactly. No cross-query state or dynamically allocated search index.

**Correctness.** Take R from the outward binary64 bound as in the checked
solver. The two endpoints per axis are q−R and q+R. Round toward the
outside using the magnitude floor and one extra binary32 magnitude code
on the side rounding away from zero, saturating at the finite extremes.
Rounding in binary64 first cannot exclude a qualifying binary32 site:
that site itself is representable in binary64 and rounding is monotone.
A point improving or tying the incumbent must pass both closed intervals.
Keeping a wave's old bound can add work but cannot drop an improvement,
since the true best distance cannot increase. The queue retains all
nonempty blocks in order. Axis selection changes work, not the answer.

Total work Θ(N) with constant scratch. The first axis reads every site;
on poor projections the other two can also need every site. The reported
`second` and `third` counts are logical coordinate slots in the selected
order (0=X, 1=Y, 2=Z). They include seeds, alignment peel and tails,
but not explicit hints, rereads for axis choice, estimate formation
or exact arithmetic. They are **not hardware memory-traffic measurements**.

## Verification and small smoke

From `nearest_neighbor/oneshot/` with the checked binary32 headers present:

```sh
g++ -std=c++20 -O3 -ffp-contract=off trusted32.cpp -o trusted-portable
./trusted-portable
g++ -std=c++20 -O3 -ffp-contract=off -march=native trusted32.cpp -o trusted32
./trusted32
./trusted32 65537 3 937 > trusted-smoke.csv
python3 -B trusted32_report.py trusted-smoke.csv
python3 -B trusted32_report.py trusted32-smoke.csv  # bundled
```

The [tests](trusted32.cpp) checked 6,291 cases per method against the
independent 18-limb schoolbook oracle, including all result bits, ties
across waves, subnormals, large exponents, nonuniform alignment, signed
zero, invalid queries, ragged spans and floating environment changes.
GCC 14.2: portable (9 methods), AVX2 and AVX-512 (15 each). Both SIMD
builds also passed ASan and UBSan with leak detection disabled.

[Exploratory smoke only](trusted32-smoke.csv): one shared Xeon Platinum
8573C host, native AVX-512, one logical CPU, 65,537 sites, seed 937,
three paired rounds per law. Ratios above one favor the fixed candidate.
This is too small to claim a reliable speedup. In particular, the
fixed-axis ablation won the uniform median.

| Law | Rivet µs | Direct × | All others × | Second slots | Third slots |
|:--|--:|--:|--:|--:|--:|
| Uniform | 31.93 | 1.097 | 0.920 | 31745 | 252 |
| Clustered | 24.54 | 1.425 | 1.071 | 12241 | 179 |
| Skew | 23.88 | 1.398 | 1.144 | 11089 | 133 |

Rivet needed zero ambiguity comparisons over 2,030 complete estimates
and materialized nine exact final distances in this smoke. Other methods
likewise needed no ambiguity handling on these nine random queries.
Constructed ambiguity cases are tested separately.

## Fixed optional independent campaign

Run one native Linux x86 host/ISA at a time in a new directory:

```sh
taskset -c 0 sh trusted32_run.sh measured-trusted  # choose one available CPU
python3 -B trusted32_report.py --campaign measured-trusted/*.csv
```

Sizes 262144 and 1000003; seeds 305711, 681893 and 817049. Seven
paired rounds per combination and distribution. Uniform, noisy
16-cluster mixture and fourth-power skew generators create finite
binary32 columns directly. Randomize method order within each trial,
touch a separate 128 MiB buffer before each call (not guaranteed cold),
and time one first answer including its final exact distance. Only
**after all timed calls for that trial** run the exhaustive oracle
and separately replay counters. No method receives the oracle result,
any precomputed input metadata or an index.

Every method accepts **the same trusted-finite columns**. No checked versus
unchecked timings, no naïve inexact controls. Divide the fastest control
median within each group by the candidate median, without switching
the candidate profile. A paired win requires beating every method in
the indicated control set in the same trial.

* **Full (4)**: scalar full estimate; binary64 SIMD scans with no
  prefetch or 512- and 2048-site lookahead.
* **Direct (12)**: Full plus scalar partial sums, native float interval
  cubes at the same three lookaheads, two first-axis slabs with scalar
  second-axis filtering, and immediate two-axis SIMD with fixed or
  adaptive ordering.
* **All others (14)**: Direct plus **fixed**, the same queue using XYZ
  order, and **branched**, the same adaptive queue using an explicit
  nonempty-mask branch. Both are also scored individually.

Keep per-host results separate. Report all seed medians, paired wins,
logical coordinate counts, full estimates, ambiguous comparisons and
exact distances per solver. The candidate is always the adaptive
128-block compacting queue (`rivet`), never the fastest variant selected
after seeing the data.
