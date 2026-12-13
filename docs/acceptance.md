# Current acceptance criteria

Earlier measurements remain reproducible checkpoints, not completion
claims under these expanded criteria. Pilot improvements do not establish
a substantial across-workload win.

## Video coding

Compare Gale not only with H.265 (HEVC) and AV1, but also with widely used
alternatives and newer, stronger references:

- AVC/H.264 (x264), VP9 (libvpx), and FFV1 in supported compression regimes.
- H.266/VVC (official [VVenC/VVdeC](https://github.com/fraunhoferhhi/vvenc)
  or VTM), and [AV2 v1.0.0](https://av2.aomedia.org/) (AVM reference).
  Report implementation support, preset and configuration instead of
  implying that a standard's theoretical best rate has been measured.

For a combined lossless claim, every reference must decode all normalized
input samples exactly. FFV1 is a lossless control, not a point on an
ordinary lossy curve. For lossy coding, compare material rate differences
on common decoded-quality intervals; report PSNR, SSIM and when available
VMAF, including disagreement or saturation. Also report exact tied-quality
points when available, and the signed full-clip/holdout results, not only
wins. A bounded-error near-lossless result is a separate regime.

Use the complete native 4K demo (104 frames) plus independent public
holdouts before making broad claims. Shorter or resized runs are pilots.
Identical timing, geometry and source samples are mandatory. If a
reference needs 10-bit I/O, document the conversion and compare the final
normalized samples; never label a path lossless unless the final hashes
match. Count all necessary headers/model data. When a reference needs a
container, extract and count all coded video packets plus required codec
private data, and state the procedure; exclude audio and unrelated
container metadata uniformly.

## CPU exact nearest-neighbor search

The primary new metric is the **time from raw input points to the first
exact answer for one query**. Keep the existing warm batched measurements
as a separate secondary outcome. A heavy index that wins only after
millions of queries does not meet this requirement.

- Start with identical in-memory input, layout and query. For every
  index, include allocation, packing, conversions, construction and one
  lookup in the measured first-answer path. Report those components
  separately as diagnostics. A no-build scan has zero index-construction
  work; compare its complete scan time, not an invented construction cost.
- Include a strong raw-layout SIMD exhaustive scan, tuned SIMD k-d
  implementations, a non-k-d exact grid, and an independently tuned CPU
  tree/index or exhaustive baseline. Approximate methods are not controls
  for an exact contract. Compare both construction cost against built
  indexes and time-to-first against all applicable controls.
- Check the same exact squared distance and minimum original ID with an
  independent oracle. Use uniform, skewed and clustered point sets across
  multiple sizes/seeds, plus off-distribution and adversarial correctness
  cases. Publish the conditions where the candidate loses.
- Report wall and CPU time, added working/retained bytes, and measured
  candidate/distance/bound work separately. State warm/cold conditioning,
  pinned CPU/ISA and input format. For completely unindexed arbitrary
  input, exact one-shot search may have to inspect every point; a timing
  improvement is not a sublinear worst-case guarantee.
