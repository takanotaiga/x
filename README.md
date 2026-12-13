# x: video coding and exact CPU search

Two from-scratch research projects, with reproducible comparisons and recorded failures. [CI](https://github.com/takanotaiga/x/actions) tests portable and SIMD code on synthetic data; performance runs remain separate.

[Current acceptance criteria](docs/acceptance.md): broader codec controls and
raw-to-first exact-answer timing, including construction. The results below are
verified checkpoints, not claims that the expanded targets are met.

## Gale video codec

The encoder and decoder are self-contained C++20 with optional SIMD. They use no existing video-codec library. FFmpeg, Python and VMAF are independent benchmark tools, not codec dependencies.

- [Build, encode and decode](codec/README.md) · [Rate-distortion protocol](benchmarks/codec/README.md) · [Raw evidence](benchmarks/codec/evidence/)
- **Verified 4K lossless:** GAL4 recreated every decoded I420 sample of the 104-frame demo. Its elementary stream is [171,705,558 bytes](benchmarks/codec/evidence/lossless-gal4-4k-all.json), 45.49% smaller than x265 slow lossless. Full-clip AV1 comparison is still pending.
- **Stronger reference settings on a prefix:** For the first eight frames, [GAL2](benchmarks/codec/evidence/lossless-gal2-4k-first8-thorough.json) is 29.93% smaller than x265 veryslow and 30.45% smaller than libaom CPU-used 1 at exact reconstruction. A prefix is not a full-clip result.
- **Lossy:** The [initial lossy pilots](benchmarks/codec/evidence/) are behind AV1 and HEVC. Bounded-error and ordinary lossy results must be reported separately from exact reconstruction.

Use the stripped video-only demo copy locally or regenerate it with [strip_demo.sh](benchmarks/codec/strip_demo.sh). Audio and auxiliary metadata are outside the experiment; source captures, credentials, and raw frames are not part of the repository.

## Exact static 3-D 1-nearest neighbor

- [API and tests](nearest_neighbor/README.md) · [Batched k-d comparison](nearest_neighbor/BATCH.md) · [Exactness and complexity](nearest_neighbor/ANALYSIS.md)
- [Hosted 262,144-point cross-check](nearest_neighbor/results/hosted-49130496409.md): warm certificate-batch throughput is 5.02× on uniform, 3.16× on clustered, and 2.81× on quartic-skew inputs versus the fastest of 12 SIMD k-d configurations, including pipelined variants. Groups use different hosted CPUs; within each group both methods use the same CPU.
- The certificates use about 65–86 MiB versus about 4 MiB, with a substantial preprocessing cost. Cache-conditioned and end-to-end results need separate treatment. Exactness means squared Euclidean distance on signed 30-bit integer triples, with ties resolved by smallest input index. The analysis is distribution-dependent and does not claim a new universal asymptotic bound.
