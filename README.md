# x: video coding, exact CPU search, and quadratic programming

Three from-scratch research projects, with reproducible comparisons and recorded failures. [CI](https://github.com/takanotaiga/x/actions) tests portable and SIMD code on synthetic data; performance runs remain separate.

[Current acceptance criteria](docs/acceptance.md): broader codec controls and
raw-to-first exact-answer timing, including construction. The results below are
verified checkpoints, not claims that the expanded targets are met.

## Gale video codec

The encoder and decoder are self-contained C++20 with optional SIMD. They use no existing video-codec library. FFmpeg, Python and VMAF are independent benchmark tools, not codec dependencies.

- [Build, encode and decode](codec/README.md) · [Rate-distortion protocol](benchmarks/codec/README.md) · [Raw evidence](benchmarks/codec/evidence/)
- **Verified full-clip 4K lossless:** GAL7 reconstructed every decoded I420
  sample of the 104-frame demo. Its [164,160,475-byte stream](benchmarks/codec/evidence/lossless-gal7-4k-all.json)
  is 47.89% smaller than x265 slow lossless and 47.34% smaller than libaom
  CPU-used 3 lossless on those same samples.
- **Three more full-clip exact controls:** The same GAL7 stream is about
  39.3% smaller than x264, 50.0% smaller than FFV1 and 63.7% smaller than
  VP9 in the [104-frame exact comparison](benchmarks/codec/evidence/exact-table-4k-all.json).
- **AV2 and VVC:** On the [256×144, eight-frame pilot](benchmarks/codec/evidence/exact-table-144p-first8.json),
  GAL7 lost to both references. An experimental GAL10 mode selected by
  whole-stream search was slightly smaller on that pilot, which was
  also used to develop it. That is not a general codec advantage.
- **Bounded error and ordinary lossy are separate:** On the full demo,
  [GAL8 B1](benchmarks/codec/evidence/near-gal8-4k-all.json) is 41.2%
  smaller than the measured x265 slow CRF 0 point and 10.6% smaller than
  the measured [x264 veryslow CRF 1 point](benchmarks/codec/evidence/near-extra-4k-all.json),
  with higher PSNR and SSIM and at most one level of error per sample.
  These are paired high-fidelity points, not full same-quality curves.
  The [ordinary lossy full-clip GAL9 test](benchmarks/codec/evidence/targets-gal9-4k-all.json)
  is dominated by a measured HEVC point.

Use the stripped video-only demo copy locally or regenerate it with [strip_demo.sh](benchmarks/codec/strip_demo.sh). Audio and auxiliary metadata are outside the experiment; source captures, credentials, and raw frames are not part of the repository.

## Exact static 3-D 1-nearest neighbor

- **One query, no index:** [Stripe window](nearest_neighbor/oneshot/README.md)
  scans the original XYZ array without construction or a hidden packed copy.
  It reaches the first exact answer faster than building a k-d tree, BVH or
  grid in the tested cases. It does **not** consistently beat the fastest
  no-build SIMD scan: see [independent hosted results](nearest_neighbor/oneshot/hosted-first-49133512385.json)
  across three distributions and two sizes, with both wins and losses.
- **Low-build and progressive search:** The optional [compact grid](nearest_neighbor/oneshot/PROGRESSIVE.md)
  builds 3.78–5.98× faster than the fastest tested SIMD k-d builds and
  1.62–2.17× faster than the tested exact grid builds, as group medians.
  An online wrapper starts without building and pays later if queries
  continue. It does not eliminate the promotion pause or improve the
  raw first-query kernel.
- **Already-columnar sites:** [Rivet on two independent AMD runners](nearest_neighbor/oneshot/column-hosted)
  reached its first exact answer 1.32–1.93× faster than the quickest of
  11 same-layout controls by group median. Two other versions of the
  same sparse queue sometimes ran faster. This does not apply to the
  interleaved XYZ layout.
- **Repeated queries:** the separately measured certified index below
  reports warm throughput without construction.

- [API and tests](nearest_neighbor/README.md) · [Batched k-d comparison](nearest_neighbor/BATCH.md) · [Exactness and complexity](nearest_neighbor/ANALYSIS.md)
- [Hosted 262,144-point cross-check](nearest_neighbor/results/hosted-49130496409.md): warm certificate-batch throughput is 5.02× on uniform, 3.16× on clustered, and 2.81× on quartic-skew inputs versus the fastest of 12 SIMD k-d configurations, including pipelined variants. Groups use different hosted CPUs; within each group both methods use the same CPU.
- The certificates use about 65–86 MiB versus about 4 MiB, with a substantial preprocessing cost. Cache-conditioned and end-to-end results need separate treatment. Exactness means squared Euclidean distance on signed 30-bit integer triples, with ties resolved by smallest input index. The analysis is distribution-dependent and does not claim a new universal asymptotic bound.

## Convex quadratic programming

The from-scratch CPU solver is in development. On the [42 public problems
used in small-instance development](qp/V6.md), v6 passed all 42 at the
verification gates; OSQP passed 31. On those 31 common passes, native
setup plus solve was 4.06× faster at the median (27 wins, 4 losses).
It was 6.21× faster cold and 17.16× faster for warm updates on 54
synthetic groups against the strongest of four tested OSQP termination
intervals per group. Held-out large sparse performance is being
evaluated under a [fixed protocol](qp/holdout/SCORING.md).
The [v4 public failures](qp/PUBLIC.md) and
[independent correctness audit](qp/audit/README.md) remain available.
