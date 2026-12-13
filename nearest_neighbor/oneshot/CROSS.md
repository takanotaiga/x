# One process, both x86 SIMD widths

Does the [stripe-window solver](README.md) beat the fastest measured
unindexed direct search on the **host**, not just a SIMD-restricted
subset? This benchmark uses the same vector, caller, cache conditioning,
queries and timer for both instruction sets. No preprocessing or index is
allowed; validation is inside every kernel. There is no runtime dispatch
or per-distribution schedule selection.

## Protocol

The two kernel translation units have identical source. GCC compiles both
with `-O3 -march=native`, adding `-mno-avx512f` to one. Thus “AVX2” in
this experiment means the native AVX2-width build with AVX-512 disabled;
it can use other native extensions. It is **not** an old processor or the
same compiler configuration as [the separate AVX2 campaign](AVX2.md).
The driver and shared `xnn::Point` and `xnn::Hit` types are independent of
the kernel SIMD width. The `XNN_RAW_TYPES_ONLY` opt-in guard excludes
ISA-specific static index code in these translation units. The actual
scans have internal linkage, avoiding cross-ISA template collisions.
The build checks for YMM and ZMM instructions in the respective objects
and rejects unexpected ZMM or mask registers in the AVX2-width build.

Sixteen functions run in shuffled order in each paired trial:

- Primary: unchanged `window` on AVX-512 (`window512` below).
- Three named alternatives: `window` at AVX2 width, and
  [`mask3-512` and `min3-512`](SWEEP.md) on AVX-512.
- Twelve direct controls: on **each** ISA, the scalar partial-distance
  kernel and full-distance SIMD with no prefetch or lookahead 256, 512 or
  1024 sites; additionally AVX2 [`pairs` and `pairs-pf`](AVX2.md).

Each first call follows a 128 MiB eviction-buffer traversal. Each repeated
measurement averages 16 other independent queries on the same raw vector.
All answers are verified against the exhaustive oracle. All input,
query and tie rules match the [one-shot protocol](README.md). The recorded
`slot` is the actual order within the trial. There is no guarantee every
load misses cache, or that the CPU has identical frequency or contention
between calls. The timings are not pooled with other machines or runs.

Use a Linux x86-64 CPU with AVX2, AVX-512F+VL, GCC and binutils.
From `nearest_neighbor/oneshot/`:

```sh
sh cross.sh                       # builds and checks both ISAs together
./cross 8193 2 937 > smoke.csv    # optional short paired benchmark
taskset -c 4 python3 cross.py measured --exe ./cross
python3 cross.py measured --replay
```

Select an available logical CPU or omit `taskset`. The full experiment
uses three fresh seeds (146527, 838357, 472891), two sizes, three laws and
eleven paired rounds. Keep `host.txt`, the six CSVs and the summary together.
Replay checks trial completeness, order slots and agreement on first-hit
IDs and distances. The executable also checks the repeated queries, which
are not individually stored. The same-process check covers 9,408 queries
per kernel, plus invalid-site and invalid-query tests.

## Results

[Bundled trials](cross-results/) on a shared virtual machine, one thread.
Reproduce the tables with `python3 cross.py cross-results --replay`.
For each seed, compare the median of a fixed candidate to the **lowest**
median among all twelve direct controls, then summarize those ratios
across seeds. The µs columns are independently summarized and their
ratio need not match the ratio column. “Wins” counts individual paired
trials where the primary beat **every** direct control. The primary is not
replaced by the fastest alternative post hoc.

### INTEL(R) XEON(R) PLATINUM 8573C; CPUs [4]; g++ (Debian 14.2.0-19) 14.2.0

First answer, wall clock, median of per-seed µs or ratios. Ratios >1 favor the indicated candidate. Best direct is independently the lowest of 12 control medians on each seed.

| N | law | best AVX2 µs | best AVX-512 µs | window512 µs | window512 × [range] | window2 × | mask3 × | min3 × | window512 wins |
|---:|:--|--:|--:|--:|--:|--:|--:|--:|--:|
| 262144 | uniform | 138.64 | 113.29 | 104.78 | 1.086 [0.924, 1.093] | 1.008 | 1.095 | 1.080 | 21/33 |
| 262144 | clustered | 137.05 | 112.13 | 103.11 | 1.092 [1.085, 1.099] | 1.022 | 1.108 | 1.091 | 23/33 |
| 262144 | skew | 160.48 | 113.35 | 104.60 | 1.077 [1.075, 1.090] | 1.014 | 1.092 | 1.076 | 23/33 |
| 1000003 | uniform | 534.92 | 410.64 | 411.07 | 1.029 [0.902, 1.064] | 0.996 | 0.929 | 1.012 | 19/33 |
| 1000003 | clustered | 796.74 | 479.36 | 429.30 | 1.054 [1.029, 1.124] | 0.969 | 1.102 | 1.097 | 15/33 |
| 1000003 | skew | 556.96 | 430.82 | 440.63 | 0.954 [0.942, 0.978] | 0.898 | 0.968 | 0.947 | 13/33 |

Same fixed window512 against fastest control for each metric:

| N | law | first CPU × | repeated wall × | repeated CPU × |
|---:|:--|--:|--:|--:|
| 262144 | uniform | 1.094 | 0.906 | 0.906 |
| 262144 | clustered | 1.094 | 0.895 | 0.895 |
| 262144 | skew | 1.077 | 0.946 | 0.946 |
| 1000003 | uniform | 1.028 | 0.960 | 0.960 |
| 1000003 | clustered | 1.052 | 1.056 | 1.057 |
| 1000003 | skew | 0.953 | 0.960 | 0.960 |

The primary won five of six size/law medians, but lost on **every**
million-site skew seed. It lost on one uniform seed at each size.
Repeated-query medians favored the fastest raw control in five out of
six groups. The large advantage against AVX2-only controls does not
transfer to this unrestricted host comparison, and the combined pass
does not establish a consistent first-answer win.
