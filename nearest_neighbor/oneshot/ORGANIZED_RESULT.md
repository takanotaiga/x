# JointRing: faster than a trusted full scan, not consistently faster than other camera-aware searches

[Preregistered gate](ORGANIZED_GATE.md) · [Before-run addendum](ORGANIZED_ADDENDUM.md) ·
[All eight group comparisons](organized-results/summary.md) · [All method medians](organized-results/medians.txt) ·
[Every timed call and check](organized-results/calls.txt)

The one approved synthetic pass finished in 18 seconds, within the
300-second cap. All 2,072 calls (37 methods × 56 queries) matched the
independent unsigned-128 exhaustive reference in both lowest-ID tie
breaking and exact squared distance. [See the input contract and proof](ORGANIZED.md).
These are 320 × 240 dense, ordered pinhole rasters, with uniform or
quartic **depth**, not independent uniform random positions in 3D.
No measured input, training, fitted camera, prebuilt index or second run.

## Trusted producer contract

* At 76,800 pixels, JointRing took **2.219–8.928 µs** across the eight
  wall-time medians, 4.405–17.388× faster than the faster of the two
  same-contract full-distance AVX-512 scans. It beat both on 56/56
  individual paired trials. These full scans check the query and
  metadata but assume valid sites just as JointRing does.
* Against **all four other structured controls**, JointRing won just
  **2/8 medians and 17/56 paired trials**. Its ratios to the strongest
  alternative ranged from 0.872× to 1.020×. A factor below one means
  a loss. Sub-percent differences on a shared machine are not a
  robust advantage.
* For outside-corner queries the extra two-plane test beat single-face
  rings in both depth laws (1.643× uniform and 1.496× quartic).
  **Recursive dual** nevertheless won both groups: 2.077 vs 2.383 µs
  and 2.358 vs 2.522 µs, respectively. The apparent advantage over
  rings did not carry over to the strongest structured method.

The original full-scan/rings gate passed. The stricter, pre-run
best-structured-method requirement failed. **Stop this route here**;
neither scaling up the study nor changing the default is warranted.

## Checked producer contract

The distinct checked API runs a full geometry and range audit on every
call. Checked JointRing took **185.776–224.424 µs** and won 2/8
medians and 25/56 paired trials against both checked alternatives.
The quartic/inside rings ratio printed as 1.000 is actually a loss:
192,074 ns for rings vs 192,079 ns for JointRing. The full audit
cannot be treated as free for arbitrary input.

## Context and measurement limits

The separate arbitrary-order group contains 16 cross-ISA kernels
plus six SIMD kd configurations, three BVHs and two grids rebuilt
independently for each query. Their input was the same dense array
but they do not rely on a camera model. Best raw medians were
35.656–39.782 µs, best build-plus-first medians 6.184–8.967 ms for
kd and 1.702–2.730 ms for non-kd. No cross-contract speed ratio
is inferred. The checked coordinate-range obligation of these
methods is not the same as checking a pixel-by-pixel camera model.

One CPU 0 on a shared Xeon Platinum 8573C, GCC 14.2.0, randomized
order and separate 128 MiB conditioning before every method. Not a
guarantee of cold cache. Each group contains only seven queries.
The wall timer is nested inside the thread CPU timer; clock overhead
is visible on very short calls and is not subtracted. The build,
search-only and total medians are computed individually; their
medians need not add. Per-control paired counts in `medians.txt`
are wins/ties **by that contract's JointRing candidate** versus the
listed alternative. Dashes indicate no same-contract pair to score.

For offline verification from this directory:

```sh
(cd organized-results && sha256sum -c evidence.sha256)
python3 -B organized_report.py organized-results
```

This checks the evidence hashes, process status, frozen manifest,
per-call oracle equality, group completeness, method order including
all shuffled slots, and regenerated summaries, without invoking the
timing executable. Executable and object hashes are recorded for
provenance; machine-specific binaries are not distributed.

