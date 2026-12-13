# Exact 1-NN from native binary32 XYZ columns

This is a separate, index-free C++20 API. It searches the **actual stored
float values**, not pre-rounded coordinates or approximate distances.
Three spans must already exist. It never builds a packed copy. Starting
with interleaved XYZ and splitting it first costs extra; this is **not**
a result for [raw AoS](README.md) or the [integer columns](COLUMNS.md).

```cpp
#include "binary32.hpp"
std::array<float, 2> x{1, 1}, y{0x1p-30f, 0}, z{0, 0};
xnn::binary32::Stats work;
auto hit = xnn::binary32::nearest({x, y, z}, {0, 0, 0}, &work);
// hit.id == 1. Straight binary32 AND binary64 squared sums tie here.
// hit.d2.word[4] == 1ULL << 42, all other words zero: D = 1.
```

Equal lengths, at most 2²⁹ sites. Reject non-finite input or query with
`std::domain_error`, including after an exact zero hit. Signed zeros have
the same value. Return the lowest zero-based input index on ties, or
`xnn::binary32::none` for empty input. The squared distance is **exact**:
interpret the nine `word` entries from least to most significant as
base-2⁶⁴ digits and multiply that unsigned integer by 2⁻²⁹⁸. The empty
sentinel's distance field is zero and should be ignored. Optional
counters accumulate in the supplied `Stats`.

## Why the filter is safe

**Representation.** Every finite binary32 number is a signed integer
multiple of 2⁻¹⁴⁹. In these units its magnitude is M shifted left by
s bits: a subnormal has s=0 and its fraction as M; a normal has the
implicit bit added and s=biased exponent−1. Thus M < 2²⁴ and s≤253.
A coordinate difference is less than 2¹²⁹ in real units, hence smaller
than 2²⁷⁸ in integer units. The sum of three squares is below
3·2⁵⁵⁶ < 2⁵⁵⁸. Nine 64-bit words (576 bits) suffice.

When required, the [solver](binary32.hpp) adds the two shifted squares
per axis and then adds or subtracts the shifted cross product according
to sign. Each unshifted term is below 2⁴⁹. A subtraction cannot
underflow because a²+b²≥2ab, and the same width bound covers all
intermediates, including before that subtraction. No floating
multiplication is used to form the final integer.

**Binary64 comparisons.** Strict IEEE binary32/binary64, ordinary
round-to-nearest and gradual underflow are the filtering environment.
With u=2⁻⁵³, a binary64 estimate T of a true nonnegative squared
distance D satisfies

```
D (1-u)^5 ≤ T ≤ D (1+u)^5 .
```

Widening is exact. Each squared difference has up to two factors of
(1±u) from squaring the rounded subtraction and one from the product.
There are at most two further rounded additions of nonnegative terms.
A nonzero difference is at least 2⁻¹⁴⁹, and nonzero squared distances
fall between 2⁻²⁹⁸ and 2²⁶⁰. No overflow or underflow in binary64.
Zero is exact. The supplied builds turn contraction off.

For incumbent estimate T, store rounded L=T(1−δ), H=T(1+δ), with
δ=2⁻⁴⁶=128u. Even allowing for rounding these endpoints,

```
(1+δ)(1-u) > ((1+u)/(1-u))^5
(1-δ)(1+u) < ((1-u)/(1+u))^5 .
```

Therefore a challenger estimate strictly below L wins and one above H
loses. On overlap, including equality, compare the exact integers and
IDs. The current exact distance is cached until the winner changes and
materialized at the end if not needed earlier. The branch control may
reject an already excessive partial sum because a subsequent
nonnegative add cannot reduce it.

**SIMD gate.** Start with up to 32 sites. H also bounds the true incumbent
distance squared from above. R = rounded(sqrt(H)·(1+δ)) covers its
radius even after two roundings. On an axis centered at q:

* If |q|>R, every competitor must have q's sign and magnitude in
  [|q|−R, |q|+R]. Test that one unsigned interval of float bit patterns.
* Otherwise test |x|≤|q|+R. This symmetric interval may admit extra
  points, not exclude a winner. In particular both encodings of zero
  are included where necessary.

A binary32 magnitude is ordered by its unsigned bits. The endpoints
use an integer conversion to the greatest finite binary32 magnitude
not exceeding a nonnegative binary64 bound, including subnormals.
Flooring the lower endpoint only widens. Flooring the upper endpoint
cannot drop an eligible binary32 magnitude. Rounding the binary64
addition or subtraction first is safe by monotonicity: every eligible
magnitude itself is exactly representable in binary64. Signed range
offsets are compared using unsigned modular subtraction. The gate
intersects the three axis masks, checks survivors and only tightens
after a vector block. A stale wider interval cannot discard a winner.

All three axes are read and tested for non-finite bit patterns even in
rejected lanes; no full-input conversion or separate validation pass outside the timer. Total work Θ(N), constant auxiliary space. On repeated
ties exact arithmetic can be needed for every point. Native columns
here do **not** have the integer columns' permission to skip validation
of secondary values.

**Floating environment.** Use strict C++ FP, default masked exceptions,
no unsafe reassociation or fast-math. The header rejects GCC/Clang
fast-math and finite-only macros. All solvers and scored controls use
the checked integer-only scan if `fegetround()` is not `FE_TONEAREST`
or `FLT_EVAL_METHOD` is not zero. On x86 SSE, non-nearest MXCSR rounding,
FTZ or DAZ also select the integer scan. The scalar widener decodes
subnormal mantissas explicitly. Other systems require ordinary IEEE
semantics and gradual underflow for the filtered path. Benchmarking
rejects a detected non-default environment rather than pooling timings.

## Reproduction and adversarial tests

From `nearest_neighbor/oneshot/`:

```sh
g++ -std=c++20 -O3 -ffp-contract=off binary32.cpp -o binary32-portable
./binary32-portable
g++ -std=c++20 -O3 -ffp-contract=off -march=native binary32.cpp -o binary32
./binary32
./binary32 8193 1 937 > smoke.csv
python3 -B binary32_report.py smoke.csv
python3 -B binary32_report.py binary32-smoke.csv
```

The [independent oracle](binary32_oracle.hpp) first forms exact signed
differences in base 2³², then accumulates schoolbook squares into 18
words instead of using the solver's cross-term expansion. The tests
check **both ID and the entire squared distance** per method. GCC 14.2:
6,224 oracle cases per method on x86 with portable, forced AVX2
(`-march=native -mno-avx512f`) and AVX-512 builds. Both SIMD builds also
passed ASan and UBSan with leak detection disabled. Cases include random
finite bit patterns, subnormals, very large cancellation, signed zeros,
ties across vector boundaries, non-finite queries and sites, ragged
columns, rounding changes and x86 FTZ/DAZ. The four pinned examples
below are in [binary32.cpp](binary32.cpp). Coordinates omitted are zero;
m=2⁻¹⁴⁹ and F is the largest finite binary32 number.

| query | site 0 | site 1 | naïve float ID | naïve double ID | exact ID |
|:--|:--|:--|--:|--:|--:|
| 0 | (2m,0,0) | (m,0,0) | 0 | 1 | 1 |
| 0 | (F,F,F) | (F,0,0) | 0 | 1 | 1 |
| 0 | (1,2⁻³⁰,0) | (1,0,0) | 0 | 0 | 1 |
| (F,0,0) | 0 | (1,0,0) | 0 | 0 | 1 |

The naïve scans are correctness illustrations, never scored competitors.

## Fixed, optional hosted protocol

Run one native host/ISA and one assigned logical CPU per output directory:

```sh
taskset -c 0 sh binary32_run.sh measured-binary32  # choose an available CPU
python3 -B binary32_report.py --campaign measured-binary32/*.csv
```

Sizes 262144 and 1000003, seeds 438523, 279821 and 713867. Seven paired
rounds per group. Generate three float arrays directly: 24-bit uniform
coordinates in [−1,1), a 95% noisy 16-cluster mixture with 5% uniform
background, and independent fourth powers of [0,1) draws. The stored
binary32 coordinates are the exact input. Per round shuffle the solvers,
touch a separate 128 MiB buffer before each (not a guaranteed cold cache),
and time a single no-build call including shape/value checks and the
final exact distance. Validate every result against the integer oracle.
Replay for counts outside timing. The CSV distance field is 144 hex
digits, most significant first, in units of 2⁻²⁹⁸.

All [controls](binary32_controls.hpp) use identical checked inputs, the
same safe estimate rules and exact overlap handling. **Full** includes
a scalar all-distance scan and three SIMD binary64 all-distance scans
(no prefetch, 512 or 2048 sites). **Direct** adds a scalar partial-sum
branch and three tight native floating-point cube scans with outward
bounds and the same prefetch choices. **All others** adds two integer
gate ablations (zero and 2048). Candidate fixed at 512. Divide the best
control median per group by the candidate median. A paired win must beat
all direct controls on the same trial. No per-seed switching, no pooling
of ISA regimes. Report overlap comparisons / full estimates per solver,
queries requiring overlap handling, and all exact distances materialized
including the final answer.

The bundled [small smoke](binary32-smoke.csv) is not a performance
campaign: one round per law, N=8193 on a shared Xeon Platinum 8573C.
Gate lost to the fastest direct control on all three. The gate formed
145 complete estimates across the three calls, needed 0 overlap
comparisons and materialized 3 exact results. Every other method also
needed zero overlap comparisons on these three queries. The pinned
counterexamples, not this benign sample, show why the fallback matters.
