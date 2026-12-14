# x: video coding, exact CPU search, and quadratic programming

Three from-scratch research projects, with reproducible comparisons and recorded failures. [CI](https://github.com/takanotaiga/x/actions) tests portable and SIMD code on synthetic data; performance runs remain separate.

[Acceptance criteria](docs/acceptance.md): broader codec controls and
raw-to-first exact-answer timing, including construction. The [QP criteria](docs/qp-acceptance.md)
separately score cold and repeated solves against verified controls. The results below are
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
- **Transfer to other sources:** On [two new normalized raw 4K prefixes](benchmarks/codec/uvg-transfer/README.md),
  GAL7 used 2.45% and 2.29% fewer bytes than the smallest tested exact
  controls. With one added AVC generation before the same exact comparison,
  the margins were 21.15% and 28.02%. These two-picture tests show sensitivity
  to source history, not a broad compression advantage.
- **AV2 and VVC:** On the [256×144, eight-frame pilot](benchmarks/codec/evidence/exact-table-144p-first8.json),
  GAL7 lost to both references. An experimental GAL10 mode selected by
  whole-stream search was slightly smaller on that pilot, which was
  also used to develop it. That is not a general codec advantage.
  On two predeclared unscaled eight-frame crops from the same demo, GAL7
  beat the tested exact VTM 24 low-delay and AVM 1.0 CPU9 modes:
  **16.65%/15.26% fewer bytes** on the [256×144 center crop](benchmarks/codec/README-roi-exact.md)
  and **23.68%/15.92% fewer bytes** on the [disjoint 512×288 crop](benchmarks/codec/README-roi-spacetime.md),
  respectively. All decoded samples matched. Neither comparison
  measures full 4K, ordinary lossy coding or another source.
  On the [first full-raster 4K I-picture](benchmarks/codec/README-intra4k.md),
  GAL7 used **18.34% fewer bytes** than VTM 24 low-delay lossless, with
  exact reconstruction. This adds native spatial evidence against VVC,
  not a temporal, full-sequence or AV2 result.
  On the separate [two-picture 4K prefix](benchmarks/codec/README-inter4k.md),
  GAL7 used **20.43% fewer bytes** than the same VVC mode, with exact
  reconstruction. VTM's second picture had the first as an active reference;
  this is not a complete GOP or full-clip comparison.
- **Bounded error and ordinary lossy are separate:** On the full demo,
  [GAL8 B1](benchmarks/codec/evidence/near-gal8-4k-all.json) is 41.2%
  smaller than the measured x265 slow CRF 0 point and 10.6% smaller than
  the measured [x264 veryslow CRF 1 point](benchmarks/codec/evidence/near-extra-4k-all.json),
  with higher PSNR and SSIM and at most one level of error per sample.
  These are paired high-fidelity points, not full same-quality curves.
  In the [preregistered natural excerpts](benchmarks/codec/README-heldout-near.md),
  GAL8 loses wherever the tested AVC, HEVC, AV1 and VVC controls overlap
  in PSNR or SSIM.
- **Ordinary lossy:** [GAL14](benchmarks/codec/evidence/NATIVE_REPACK.md)
  cuts the 104-frame GAL12 stream by 7.89% at exactly the same decoded
  samples. At this point, [separate same-score estimates](benchmarks/codec/evidence/targets-gal14-4k-all.json)
  versus HEVC are −3.94% (PSNR), +6.41% (SSIM), and −4.50% (VMAF); versus
  AV1 they are +5.45%, +11.79%, and −12.72%. These are estimates for
  three different targets, not a joint codec win.
  An [optional chroma-only pass](codec/experiments/chroma-stream) adds
  139 bytes, leaves luma unchanged and raises full-clip SSIM to 0.974389.
  Its separate AV1 PSNR/SSIM estimates still lose. [GAB8](benchmarks/codec/README-gab8.md)
  narrows the anchor-rate gap in a small bounded-error test, but still
  [loses to HEVC and AV1](benchmarks/codec/README-gab8-controls.md) there.

Use the stripped video-only demo copy locally or regenerate it with [strip_demo.sh](benchmarks/codec/strip_demo.sh). Audio and auxiliary metadata are outside the experiment; source captures, credentials, and raw frames are not part of the repository.

## Exact static 3-D nearest-neighbor search

- **One query, no index:** [Stripe window](nearest_neighbor/oneshot/README.md)
  scans the original XYZ array without construction or a hidden packed copy.
  It reaches the first exact answer faster than building a k-d tree, BVH or
  grid in the tested cases. It does **not** consistently beat the fastest
  no-build SIMD scan: see [independent hosted results](nearest_neighbor/oneshot/hosted-first-49133512385.json)
  across three distributions and two sizes, with both wins and losses.
  [Raw first-answer limits](nearest_neighbor/oneshot/RAW_LIMITS.md)
  separates the inspection bound from measured runtime.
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
- **Trusted-finite binary32 columns:** [The optional exact path](nearest_neighbor/oneshot/trusted32-hosted)
  was 1.11–1.85× faster than the quickest of 12 same-contract direct
  controls by group median. Adding two close variants leaves a loss on
  AVX2 uniform input. Callers must already guarantee finite sites in
  separate XYZ arrays. The [checked binary32 comparison](nearest_neighbor/oneshot/binary32-hosted)
  and [parallel interleaved XYZ comparison](nearest_neighbor/oneshot/parallel-hosted)
  did not consistently beat the strongest controls.
  On [one measured plant reconstruction](nearest_neighbor/oneshot/MEASURED32_RESULT.md),
  the trusted path beat the direct controls on held-out positions but
  neither path won any exterior-query seed. File read, decode and column
  conversion were measured separately.
- **16 queries supplied together, raw input:** [QMask](nearest_neighbor/oneshot/QMASK_RESULT.md)
  needs no data index and checks the interleaved signed-30 XYZ input once.
  It beat the fastest of 41 controls by 1.40–2.26× across six synthetic
  groups. The [independent full-range holdout](nearest_neighbor/oneshot/QMASK_HOLDOUT.md)
  reproduced 1.60–2.14× across eight groups, winning all 56 paired
  batches. Tied and late-arrival workloads made it about 4.6–4.8× slower
  than the fastest control in that holdout. This is time to all 16 answers,
  not a single-query latency improvement.
- **Repeated queries:** the separately measured certified index below
  reports warm throughput without construction.

- [API and tests](nearest_neighbor/README.md) · [Batched k-d comparison](nearest_neighbor/BATCH.md) · [Exactness and complexity](nearest_neighbor/ANALYSIS.md)
- [Hosted 262,144-point cross-check](nearest_neighbor/results/hosted-49130496409.md): warm certificate-batch throughput is 5.02× on uniform, 3.16× on clustered, and 2.81× on quartic-skew inputs versus the fastest of 12 SIMD k-d configurations, including pipelined variants. Groups use different hosted CPUs; within each group both methods use the same CPU.
- The certificates use about 65–86 MiB versus about 4 MiB, with a substantial preprocessing cost. Cache-conditioned and end-to-end results need separate treatment. Exactness means squared Euclidean distance on signed 30-bit integer triples, with ties resolved by smallest input index. The analysis is distribution-dependent and does not claim a new universal asymptotic bound.

## Convex quadratic programming

The from-scratch solver is under development. It has measured gains on
[planted dense](qp/V8.md) and [sparse stress](qp/V9.md) families.
That does not imply broad superiority. On the [96 larger Maros–Mészáros
cases](qp/holdout/RESULTS-v7.md), v7 passed 47 with the published gates.
On the [four ordered OQP sequences](qp/oqp/RESULTS-v8.md), v8 had two
large speed gains over OSQP, a slower sequence, and a timeout.
On the [14 prespecified QPLIB problems](qp/fresh/RESULTS-v9.md),
v9 passed 5, as did OSQP and PIQP. Only four shared passes entered each
of those timings. A [v13 repeat](qp/fresh/RESULTS-v13.md) passed the same
5 cases with the same gates. The [v12 unplanted synthetic test](qp/V12.md)
was mixed versus the best passing references, while the
[v13 singleton-reduction experiment](qp/V13.md) improved a specific
bounded dense family. The [evidence map](qp/EVIDENCE-MAP.md) summarizes
public failures without pooling the datasets.

The optional [v15 continuation](qp/V15.md) was 2.83× faster than the
fastest verified external control across five updates on a fresh synthetic
seed. Including setup, the first solve and format/copy costs, the median
gain was 1.39×. [Optional v16 cold acceleration](qp/V16.md) was 2.49×
versus the best verified OSQP settings but only 1.15× versus the fastest
eligible external method across 18 held-out groups. Dense PIQP beat it on
all three singular dense cases in that holdout. The [affine presolve
screen](qp/AFFINE_GATE.md) sped up reducible problems against v16, but
did not pass the external performance gate. None of these tests establishes
broad superiority.
