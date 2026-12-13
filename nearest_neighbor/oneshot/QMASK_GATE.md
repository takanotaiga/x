# Proposed gate: all 16 exact answers from one raw input

**Frozen protocol, 2026-12-13 UTC. No timing performed for this prototype.**
This is a different operation from a single query with no future query
known. It applies to ordinary, unsorted signed-30-bit XYZ sites.
See [QMask](QMASK.md) for the proof and untimed work results.

## Fixed candidate, fresh synthetic data

Use the AVX-512 case of `micro::qmask<true>` at Q=16, with no counters.
Exactly 512 full-distance seed sites, 1,024 bins per axis, build before
sites 512, 8,192 and 65,536. No per-case selection or retuning. Every
method receives the same immutable ordinary 12-byte/site vector and
16 simultaneous queries; the first clock starts before checking, lookup
setup, preprocessing or index construction. Stop only after **all 16**
hits (squared distance and original ID) are available, before index
destruction. Include query initialization within the solver, validity
checks, any transforms, packing and incremental updates. No hidden site
validation, calibration scan, saved index or warm-up invocation.

Use `micro::generate(N,law,seed)` exactly as in `qmask_cases.hpp`.
The nine groups g=0..8 in the following order use independent seeds
4,712,927 + 4,099·g + 257·t for t=0,1,2,3,4. One fresh vector and
16-query batch per (g,t), no resampling, one call per method.

| Groups | N | Ordered laws | Scoring |
|---|---:|---|---|
| 0–2 | 262,144 | uniform, clustered, skew | primary |
| 3–5 | 1,000,003 | uniform, clustered, skew | primary |
| 6–8 | 262,144 | off, ties, late | hostile, always report |

The uniform cube is width 2^26. Clustered means 95% around the same
16 centers and 5% uniform. Skew uses two repeated integer squarings
of initially uniform coordinates, each rescaled to that width. Off uses
the clustered site law and uniform queries. Ties and late are the two
prespecified order/degeneracy counterexamples in the work test. Q=1
and Q=4 are **untimed work diagnostics only** and never pooled.

## Fixed controls and order

42 methods, including the candidate. Reset this list in declaration order
before each shuffle:

1. Candidate bitmap, then `plain-map` (QMask scalar lookup ablation),
   `partial`, `tile1`, `tile4`, `across` from `qmask_controls.hpp`.
   These five alternatives check the vector once for the whole batch.
   Same-validity fused comparisons matter: sixteen separately validated
   single-query scans alone are not an adequate baseline.
2. All 19 [cross-ISA](STREAM8.md) kernels, in order returned by
   `cross::kernels2()` then `cross::kernels512()`, built with
   `-DXNN_STREAM8`, including the optional stream8, raw8x16 and
   raw8x64. Add the other five [AVX-512 sweep](SWEEP.md) stripe
   schedules missing from this set: mask4-512, mask4-1024, min4-256,
   min4-512 and min4-1024. Each runs its unmodified checked single-query
   implementation on the same sites for the 16 queries in order under
   a single timer. No conditioning between queries.
3. Construct a new `SimdKdTree` for each leaf size 8, 16, 32, 64, 128,
   256 respectively, then call `nearest_many` once (two groups of eight).
4. Construct fresh `stream::BoxTree` BVH at leaf sizes 32, 64 and 128;
   `FacetGrid(p,8,false,false)` (flat); `FacetGrid(p,8)` (adaptive);
   `stream::Compact(p,24)` (cheap build). Use `nearest_many` where
   supported, otherwise loop over `nearest`. Report construction time
   separately but score only the total including it.

## Execution and decision

* One future campaign only, after review and a second freeze of runner
  and replay script hashes. Single thread, logical CPU 0 on the same
  Intel Xeon Platinum 8573C Linux x86-64 host. GCC 14.2, C++20,
  `-O3 -march=native -ffp-contract=off -Wall -Wextra -I.. -DXNN_STREAM8`,
  separately compile `cross_kernel.cpp` once adding `-mno-avx512f`
  and once native. Check both vector widths; no LTO. Capture CPU,
  compiler, flags and executable SHA-256 before the run.
* Iterate g outer, t inner. One continuous `mt19937_64(4790587)`
  shuffles all 42 methods per (g,t) using descending Fisher–Yates with
  unsigned rejection sampling. Touch one word of every 64-byte line
  of a separate 128 MiB buffer before each call, outside the timer.
  This conditions caches but does not prove all accesses miss DRAM
  caches. Record raw monotonic wall and thread CPU ns, without subtracting
  overhead. Generate cases and the independent 128-bit oracle outside
  the timer. Check all 16 hit IDs and all 16 distances for each call.
  Save every method/slot, build and total times, oracle comparison and
  answer digest. No retry, trimming, timing-based selection or outlier
  exclusion. 42 × 9 × 5 = 1,890 calls, 30,240 checked answers.
* Stop on any mismatch, missing row or 300-second campaign wall limit.
  An incomplete campaign is unscored. Report per-group medians of five
  trials for wall and CPU and paired wins, including losses. Show best
  single-validation fused alternative, best repeated direct SIMD/stripe,
  best SIMD kd+build, best non-kd+build, and best of **all 41** control
  medians divided by the fixed candidate median. The ablation counts
  against the candidate too. Ratios above one favor QMask.
* **One decisive gate**: all six primary wall ratios against the fastest
  of all 41 controls must be at least 1.25, using unrounded medians.
  Otherwise record the failure and stop. Even a pass says nothing
  about asynchronous first-answer latency, general real-valued input,
  universal algorithmic superiority, other hardware or the three
  separately disclosed adverse workloads.
