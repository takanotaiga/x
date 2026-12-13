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
- **Broader exact prefix controls:** On the [first eight 4K frames](benchmarks/codec/evidence/exact-table-4k-first8.json),
  GAL7 is 38.42% smaller than x265 veryslow, 38.87% smaller than libaom
  CPU-used 1, 35.57% smaller than x264 veryslow, 43.61% smaller than FFV1,
  and 55.50% smaller than the VP9 control. The additional codecs still
  need full-clip evidence; this is not an equal-quality lossy result.
- **AV2 counterexample:** On the independent [256×144, eight-frame exact control](benchmarks/codec/evidence/exact-table-144p-first8.json),
  reference AV2 used 169,584 bytes versus GAL7’s 186,772. There is no
  general codec superiority claim.
- **Lossy:** The [initial lossy pilots](benchmarks/codec/evidence/) are behind AV1 and HEVC. Bounded-error and ordinary lossy results must be reported separately from exact reconstruction.

Use the stripped video-only demo copy locally or regenerate it with [strip_demo.sh](benchmarks/codec/strip_demo.sh). Audio and auxiliary metadata are outside the experiment; source captures, credentials, and raw frames are not part of the repository.

## Exact static 3-D 1-nearest neighbor

- **One query, no index:** [Stripe window](nearest_neighbor/oneshot/README.md)
  scans the original XYZ array without construction or a hidden packed copy.
  It reaches the first exact answer faster than building a k-d tree, BVH or
  grid in the tested cases. It does **not** consistently beat the fastest
  no-build SIMD scan: see [independent hosted results](nearest_neighbor/oneshot/hosted-first-49133512385.json)
  across three distributions and two sizes, with both wins and losses.
- **Repeated queries:** use the separately measured certified index
  below; warm throughput does not include construction.

- [API and tests](nearest_neighbor/README.md) · [Batched k-d comparison](nearest_neighbor/BATCH.md) · [Exactness and complexity](nearest_neighbor/ANALYSIS.md)
- [Hosted 262,144-point cross-check](nearest_neighbor/results/hosted-49130496409.md): warm certificate-batch throughput is 5.02× on uniform, 3.16× on clustered, and 2.81× on quartic-skew inputs versus the fastest of 12 SIMD k-d configurations, including pipelined variants. Groups use different hosted CPUs; within each group both methods use the same CPU.
- The certificates use about 65–86 MiB versus about 4 MiB, with a substantial preprocessing cost. Cache-conditioned and end-to-end results need separate treatment. Exactness means squared Euclidean distance on signed 30-bit integer triples, with ties resolved by smallest input index. The analysis is distribution-dependent and does not claim a new universal asymptotic bound.

## Convex quadratic programming

A from-scratch CPU solver is in development; no speed claim yet. See the
[QP correctness and timing contract](docs/qp-acceptance.md). It compares
OSQP and independent CPU controls at equal independently checked accuracy,
with cold setup-plus-solve and repeated updates reported separately.
