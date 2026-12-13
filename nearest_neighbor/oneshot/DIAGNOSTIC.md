# A first-answer diagnostic, not a new default

Can a checked raw 3D scan do less arithmetic than [stream8](STREAM8.md)
without changing its memory schedule? **Dual16 used fewer vector predicate
instructions but gave no reliable speedup.** It beat stream8's first-answer median
in only 7 of 18 new seed/size/law groups. Both beat the 14 conventional
direct controls in all 18 groups in this campaign. That last result
does **not** reproduce the earlier timing regime.

## Replaying a loss

This is exactly the million-site quartic-skew seed where stream8 had
lost. [The historical CSV](stream8-results/n1000003_s262019.csv) and
[both replays](diagnostic-results/replay/) agree on all first answers
(squared distance and original index) across the 19 shared methods,
11 trials and 3 laws. For skew alone, medians over the same 11 inputs:

| 1M skew, seed 262019 | fastest direct | raw µs | stream8 µs | raw/stream8 × | check8 µs |
|:--|:--|--:|--:|--:|--:|
| historical | AVX512F+VL/raw8x64 | 366.56 | 385.52 | 0.951 | n/a |
| unchanged replay | AVX512F+VL/raw8x64 | 396.07 | 376.74 | 1.051 | n/a |
| diagnostic replay | AVX512F+VL/raw8x64 | 491.88 | 416.80 | 1.180 | 416.13 |

The first replay used a byte-identical `cross8` executable, not just the
same flags. Next, the separate diagnostic driver linked those same
AVX2 and AVX-512 objects but added three slots, changing the shuffled
order and binary layout. These runs were sequential. Even the identical
binary flipped the ranking. The change in the raw control's time is
large relative to the proposed gain; there is no evidence for attributing
that movement to a better search algorithm.

[Host and hashes](diagnostic-results/host.txt): shared virtual Xeon
Platinum 8573C, affinity restricted to logical CPU 4, GCC 14.2,
binutils 2.44. The 2300 MHz reading from `/proc/cpuinfo` is informational,
not a measurement of sustained frequency. No counters for contention,
clock changes, cache misses or DRAM traffic. No specific cause inferred.

### How close is the scan to just checking the input?

`check8` validates every coordinate with the same eight runs, 64-site
groups and 128-site lookahead. `check1` uses one run and 256-site
lookahead. Both deliberately return a sentinel; neither is a solver,
a competitor or a mathematical lower bound. The skew replay needed
607 [423, 1187] full distances for stream8, 743 [523, 3807] for Dual16
(median [min, max]), against 1,000,003 for the direct exhaustive scan.
Yet stream8 was within 1 µs of check8's median.

For 1,000,003 unpadded triples the logical payload is 12,000,036 bytes
(11.44 MiB) spanning 187,501 or 187,502 64-byte lines depending on
alignment. Checked signed-30-bit input requires examining every coordinate
for invalid high bits, including after a zero-distance hit. Both kernels
read the full payload, plus survivors reread for exact evaluation.
This is **not** a 12N-byte DRAM bound: prefetches, cache residency and
rereads differ. A successful raw call must take Ω(N) inspections at fixed
SIMD width, regardless of full-distance count. The special case of
unchecked prevalidated sites is not this benchmark.

Dividing 12N by time gives *useful payload* GB/s. To halve 366.56 µs
would require 65.47 GB/s; the matched diagnostic check8 sustained
28.84 GB/s on that metric. Across three fresh 1M-skew seeds the median
check8 rate was 31.46 GB/s and the twofold target versus the now slower
direct controls was 36.98 GB/s. This comparison suggests where to look;
it does not prove a bandwidth ceiling. Search can even time slightly
faster than the proxy. Less distance arithmetic alone did not make a
large, portable first-answer gain appear.

## One fixed alternative: pair high-word tests

Keep stream8's first 32 sites, group schedule, prefetch, exact 32-bit
residual window and scalar tail. Each 64-site group folds four blocks of
16 sites. Only the main gate changes. The C++ implementation is in
[dual16.hpp](dual16.hpp); it additionally requires AVX-512BW and BMI2,
even though the shared CSV labels this kernel with its family's
`AVX512F+VL` ISA tag.

For each signed coordinate x, duplicate h = floor(x / 65536) into
two 16-bit lanes using VPSHUFB. From the incumbent squared distance
D, use the same corrected integer R = min(floor(sqrt(D)), 2³⁰−1) as
stream8. The endpoints q ± R are signed-32 safe. Let L and H be their
floored high words. One VPADDW and masked unsigned comparison test both:

* even: (h + 8192) mod 65536 ≤ 16383, exactly signed-30-bit validity;
* odd: (h − H − 1) mod 65536 ≤ 65534 − (H − L), exactly h **outside**
  [L,H]. This is the circular complement of a closed interval, with
  0 ≤ H − L ≤ 32768.

AND across the four blocks. After complement, any even bit is an error.
Extract the odd bits by PEXT and concatenate across the three registers.
If all three XYZ bits survive, evaluate **all four** sites in that stripe
by their exact squared distance and original ID. A true improvement or
tie is inside the original closed window on every axis, hence also in
the projected window. Each group therefore ends with the same incumbent
as stream8, including out-of-order ties. The work replay checks equal
update counts and nondecreasing numbers of full distances.

Quantization can admit up to 65,535 extra coordinate units per side,
on top of cross-block false positives. On skew, seed 724049, trial 0,
N = 1,000,003, Dual16 evaluated **38,383 vs 583** full distances
(673.081 vs 419.447 µs; check8 374.730 µs). Both found D = 416953,
ID = 828729 with 11 post-seed group updates. Both scans are Θ(N)
time and O(1) auxiliary storage. A claim for the expected number of
exact evaluations under the original window does not automatically
carry over to this coarser gate.

### Static instruction check

At 64 sites both use twelve 64-byte vector loads and (in bounds)
twelve prefetch hints. The original source performs 12 bias adds, 12
ORs, 12 offsets and 12 comparisons. Here GCC combined ORs with six
VPTERNLOGD instructions, making **42** vector predicate instructions.
Dual16 emits **36** (12 shuffles, 12 adds, 12 compares) but needs
three PEXT, five KMOVD and additional mask/scalar logic.

`audit.py` counted from the return point of the prefetch block through
the no-survivor conditional branch, inclusive. For the recorded binary,
stream8 0x1788d..0x17a68: **81 static instructions**, including six
vector copies. Dual16 0x6ad5..0x6c9a: **84**. This excludes the prefetch
dispatch and hints, prologue, candidate work and tails. These are not
retired-instruction, µop or cycle counts. The optional audit rejects
unrecognized compiler shapes rather than inventing an estimate.

## Held-out protocol and crossover

One fixed Dual16 schedule, no per-seed choice. Seeds 512353, 724049,
831809; two N, three laws and eleven shuffled paired rounds per group.
All 19 original kernels remain, including 14 direct controls in the same
process. All receive the same raw AoS and must validate it. No index,
packing or preprocessing. Each method gets a 128 MiB conditioning pass
(not guaranteed cold), one timed answer, then 16 new queries timed as
a block. The 20 solvers returned 3,960 first and 63,360 repeated exact
answers checked against brute force. The two other methods only validate
input. Counts are from separate untimed executions.

The tables use wall time. Per group, take the **minimum of 14 control
medians** at each endpoint. Speedup = control time / candidate time.
Summaries are medians over seeds, with [min, max] for speedup. Ratios
are formed within seed, not from separately aggregated times. The
second table uses candidate / proxy **time** instead; below one means
faster than validation-only. Full = median number of full distances
on the first query. Max = worst individual count across the 33 trials.

For a no-build method j, let F be its median first time, E its median
of (first + 16 × repeated mean). At integer K in [1,17] interpolate
F + (K−1)(E−F)/16 and report where the candidate beats **every** direct
control's line. Only K=1 and K=17 were measured. The intermediate K
estimates are not timed prefixes, nor a prediction for reusable indexes.
At 17 queries stream8 won 16/18 and Dual16 won 17/18. Severe negative
groups are retained below; these are noisy shared-host data.

| N | law | best raw µs | check8 µs | stream8 µs | Dual16 µs | stream8 × | Dual16 × |
|--:|:--|--:|--:|--:|--:|--:|--:|
| 262144 | clustered | 170.94 | 95.21 | 97.88 | 97.47 | 1.749 [1.623, 1.752] | 1.754 [1.657, 1.759] |
| 262144 | skew | 171.42 | 93.06 | 99.91 | 101.97 | 1.721 [1.612, 1.722] | 1.681 [1.611, 1.700] |
| 262144 | uniform | 171.26 | 92.93 | 101.42 | 104.23 | 1.646 [1.249, 1.695] | 1.264 [1.227, 1.643] |
| 1000003 | clustered | 651.60 | 394.13 | 399.23 | 409.46 | 1.628 [1.537, 1.645] | 1.521 [1.132, 1.642] |
| 1000003 | skew | 649.04 | 381.49 | 386.48 | 389.50 | 1.559 [1.489, 1.746] | 1.605 [1.519, 1.743] |
| 1000003 | uniform | 660.98 | 377.00 | 386.17 | 381.65 | 1.645 [1.588, 1.718] | 1.677 [1.590, 1.745] |

| N | law | check8 GB/s | needed for 2× GB/s | stream8/check8 | Dual16/check8 | stream8 full | Dual16 full | max Dual16 |
|--:|:--|--:|--:|--:|--:|--:|--:|--:|
| 262144 | clustered | 33.04 | 36.80 | 1.051 | 1.030 | 140 | 244 | 964 |
| 262144 | skew | 33.80 | 36.70 | 1.070 | 1.093 | 524 | 540 | 12500 |
| 262144 | uniform | 33.85 | 36.74 | 1.091 | 1.125 | 812 | 852 | 1344 |
| 1000003 | clustered | 30.45 | 36.83 | 1.042 | 1.115 | 179 | 423 | 5735 |
| 1000003 | skew | 31.46 | 36.98 | 0.995 | 1.021 | 651 | 971 | 38383 |
| 1000003 | uniform | 31.83 | 36.31 | 1.024 | 1.009 | 831 | 887 | 1815 |

| N | law | seed | best first raw | stream8 × (1 / 17) | Dual16 × (1 / 17) | stream8 interval | Dual16 interval |
|--:|:--|--:|:--|--:|--:|:--|:--|
| 262144 | clustered | 512353 | AVX512F+VL/raw8x64 | 1.752 / 1.657 | 1.754 / 1.771 | 1–17 | 1–17 |
| 262144 | clustered | 724049 | AVX512F+VL/raw8x64 | 1.623 / 1.588 | 1.657 / 1.518 | 1–17 | 1–17 |
| 262144 | clustered | 831809 | AVX512F+VL/raw8x64 | 1.749 / 1.581 | 1.759 / 2.010 | 1–17 | 1–17 |
| 262144 | skew | 512353 | AVX512F+VL/raw8x64 | 1.722 / 1.633 | 1.681 / 1.537 | 1–17 | 1–17 |
| 262144 | skew | 724049 | AVX512F+VL/raw8x64 | 1.721 / 1.777 | 1.700 / 1.681 | 1–17 | 1–17 |
| 262144 | skew | 831809 | AVX512F+VL/raw8x64 | 1.612 / 0.522 | 1.611 / 1.873 | 1 | 1–17 |
| 262144 | uniform | 512353 | AVX512F+VL/raw8x64 | 1.249 / 1.264 | 1.227 / 1.187 | 1–17 | 1–17 |
| 262144 | uniform | 724049 | AVX512F+VL/raw8x64 | 1.646 / 1.587 | 1.643 / 1.603 | 1–17 | 1–17 |
| 262144 | uniform | 831809 | AVX512F+VL/raw512 | 1.695 / 1.800 | 1.264 / 0.727 | 1–17 | 1 |
| 1000003 | clustered | 512353 | AVX512F+VL/raw1024 | 1.628 / 1.654 | 1.521 / 1.567 | 1–17 | 1–17 |
| 1000003 | clustered | 724049 | AVX512F+VL/raw8x64 | 1.645 / 1.610 | 1.642 / 1.623 | 1–17 | 1–17 |
| 1000003 | clustered | 831809 | AVX512F+VL/raw8x64 | 1.537 / 0.531 | 1.132 / 1.288 | 1 | 1–17 |
| 1000003 | skew | 512353 | AVX512F+VL/raw1024 | 1.559 / 1.511 | 1.519 / 1.387 | 1–17 | 1–17 |
| 1000003 | skew | 724049 | AVX512F+VL/raw8x64 | 1.489 / 1.555 | 1.605 / 1.549 | 1–17 | 1–17 |
| 1000003 | skew | 831809 | AVX512F+VL/raw8x64 | 1.746 / 1.454 | 1.743 / 1.433 | 1–17 | 1–17 |
| 1000003 | uniform | 512353 | AVX512F+VL/raw8x64 | 1.588 / 1.630 | 1.590 / 1.553 | 1–17 | 1–17 |
| 1000003 | uniform | 724049 | AVX512F+VL/raw512 | 1.718 / 1.614 | 1.745 / 1.612 | 1–17 | 1–17 |
| 1000003 | uniform | 831809 | AVX512F+VL/raw8x64 | 1.645 / 1.308 | 1.677 / 1.871 | 1–17 | 1–17 |

## Reproduce

Run from `nearest_neighbor/oneshot/` on Linux with GCC, binutils,
AVX2, AVX-512F+VL+BW and BMI2. Change CPU 4 to an available logical
CPU. Neither the original driver nor the default solver is modified.

```sh
set -e
sh diagnose.sh
./diagnose 8193 2 937 > smoke.csv
python3 diagnostic_report.py smoke.csv
# Optional GCC 14.2 / binutils 2.44 loop-shape check, not a CI gate:
python3 audit.py ./diagnose

mkdir -p measured-diag
for s in 512353 724049 831809; do
  for n in 262144 1000003; do
    taskset -c 4 ./diagnose "$n" 11 "$s" > "measured-diag/n${n}_s${s}.csv"
  done
done
python3 diagnostic_report.py measured-diag/n*.csv
python3 diagnostic_report.py diagnostic-results/n*.csv  # bundled

taskset -c 4 ./cross8 1000003 11 262019 > original-driver.csv
taskset -c 4 ./diagnose 1000003 11 262019 > diagnostic-driver.csv
python3 replay.py stream8-results/n1000003_s262019.csv original-driver.csv diagnostic-driver.csv
python3 replay.py stream8-results/n1000003_s262019.csv \
  diagnostic-results/replay/original-driver.csv diagnostic-results/replay/diagnostic-driver.csv
```

The no-argument test checks 10,688 queries per solver plus invalid
sites, malformed queries, out-of-order ties, tails and 8,388,608 word
predicate checks (all high words × 128 endpoint/radius samples). It
also ran under ASan+UBSan on the diagnostic translation unit; the
existing paired control objects were not instrumented in that run.
