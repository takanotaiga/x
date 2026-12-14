# Shelf: coding a smaller picture before each full anchor

**Rejected at development.** The extra reference reduced full-size
anchor bytes at all 12 clip/Q pairs, but the three added packets per
file cost more than they saved **every time**. At matched quality the
complete files were **16.19–23.37% larger** than ordinary GAL14.
There is no default change, transfer result or claim against all codecs.

## Complete files at matched quality

Positive numbers mean SHF14 is larger. The controls are GAL14, pooled
Gale (GAL11–14), libaom CPU 3 and x265 slow. All six score intervals
qualified. The [frozen gate](protocol.md) required at least 8% smaller
than both Gale controls with no external regression on **each** row.
None passed. The reserved transfer sources were not acquired.

| Input | Matched score | Common interval | vs GAL14 | vs pooled Gale | vs AV1 | vs HEVC |
|:--|:--|:--|--:|--:|--:|--:|
| flower | PSNR | 30.651489–38.745396 | +20.67% | +18.00% | +78.43% | +44.64% |
| flower | SSIM | 0.927865–0.982476 | +23.37% | +23.65% | +104.02% | +74.95% |
| highway | PSNR | 36.825826–40.011042 | +17.22% | +18.44% | +148.88% | +46.61% |
| highway | SSIM | 0.906635–0.936857 | +16.19% | +17.79% | +195.92% | +61.54% |
| silent | PSNR | 35.148049–39.872651 | +21.80% | +23.56% | +73.98% | +48.97% |
| silent | SSIM | 0.918804–0.963720 | +23.10% | +24.88% | +90.07% | +51.44% |

Each score is matched separately. The pooled column first discards
dominated **observed points** across all four stock profiles, then
interpolates log file size on those knots. It is not the pointwise
minimum of interpolated curves: adding an otherwise nondominated
point above a chord can make the pooled interpolant worse than GAL14.
Integrate each line on the shared interval, subtract the interval
means, exponentiate and subtract one. No extrapolation, no same-CRF
comparisons, no claim of a joint perceptual quality match.

## Where did the savings go?

Example ledger at Q22, in bytes. “Other” includes all changes to
B pictures, display packets and header. These are same-setting
diagnostics only, **not** quality matches.

| Input | GAL14 I/P | SHF14 full anchors | Added canvas | Other bytes Δ | GAL14 file | SHF14 file |
|:--|--:|--:|--:|--:|--:|--:|
| flower | 50,292 | 44,213 | 22,239 | -239 | 83,461 | 99,382 |
| highway | 8,618 | 5,412 | 5,156 | -272 | 15,241 | 16,919 |
| silent | 14,231 | 7,395 | 9,616 | +115 | 18,331 | 21,226 |

For instance, on silent the full anchors shed 6,836 bytes, but the
added smaller anchors cost 9,616. Despite that higher rate the decoded
display lost 0.255 dB PSNR and 0.003570 SSIM. Omitting the base-layer
charge would reverse the conclusion. Across the 12 pairs, the complete
file grew 4.89–25.17% at the same Q.

## Why try the anchor layer?

On an earlier 33-picture, 3840×304 GAL14 Q24 strip, [the tier-0
counters](../support-map/stats.txt) assigned 52.14% of **all 311,810
bytes** to I/P bins and 46.19% to their spectral syntax alone. Summing
the last four bit counters (not symbol counts) in the first row gives
1,152,231.24 bits. This beat the 35% exposure prerequisite. That is
information carried by the original file, not evidence of inefficiency.
The script recalculates the gate from those aggregates, without using
the crop for this test.

## What is encoded?

Shelf is an opt-in C++20 profile built in a scratch directory. Its
header starts with `SHF`, **not** `GAL`. Dimensions must be multiples
of four, at least 32 per side. The binary takes the ordinary
`encode-super`, `refine`, `repack`, `unpack`, `decode` commands but
only for SHF11 through SHF14. It rejects Q=0. The stock lossless path
and all production sources stay unchanged.

Before **each** full-resolution I/P packet:

1. Average 2×2 samples in each plane, rounding halves upward. Code
   that smaller picture in a separate reference and entropy loop.
   The first uses spatial prediction; later pictures predict from
   the previous reconstructed smaller anchor. Its transform step
   in sixteenths is max(12, 6Q), versus max(12, 11Q) for the
   full-size anchors. The lower layer gets its own range termination,
   size and CRC for each picture and is included in the entropy repack.
2. Use the **reconstructed** smaller picture, with its in-loop filter,
   to produce a reference at native size. At quarter phase the taps
   are (−9, 111, 29, −3)/128, reversed at three quarters. Clamp border
   support and round and clip only after both axes. There are no
   source-dependent decoder weights or side files.
3. Run full region, motion and transform coding. The first full
   picture can reference its own canvas. Later anchors can reference
   their canvas, the preceding full anchor or a bidirectional blend,
   using unit vector scaling. Spatial modes remain available.
   Subsequent B pictures predict from reconstructed **full**
   endpoints. Restoration and delayed display filtering remain active.

This is an extra reference plus ordinary coded corrections, not a
critically sampled wavelet transform. The design can pay twice for
the same frequency content. It does not produce a stock-decodable file.

## Reproduction

The [protocol](protocol.md) and [freeze](freeze.sha256) cover the
algorithm, thresholds, source list and measurement code, including
the stock decoder and helper dependencies. SHA-256 of the manifest:
`58ff8cd3353a7d03f618caf5663dbe23f9a2d37bbf81a44ebbb35fb6cb69866c`.
The [evidence](evidence.json) contains sizes, scores, input and output
hashes, and packet totals, not footage or bitstreams.

From the repository root, replay without media:

```sh
e=codec/experiments/shelf
sha256sum -c "$e/freeze.sha256"
python3 -B "$e/review.py"
```

For a full development rerun (Linux x86-64, GCC 14.2,
FFmpeg 7.1.6; exact bytes and hashes can vary by build):

```sh
d=$(mktemp -d)
mkdir "$d/build"
sh "$e/build.sh" "$d/build"
python3 -B "$e/test.py" "$d/build"
python3 -B "$e/run.py" acquire "$d/build" "$d/dev" development
python3 -B "$e/run.py" measure "$d/build" "$d/dev" development
python3 -B "$e/review.py" "$d/dev/evidence.json"
```

The CLI test exercises single pictures, partial tiles, incomplete
intervals, portable decode, repack/unpack, truncated and corrupt
packets, trailing data, incompatible formats, dimensions and Q=0.
The sweep used the first 17 frames of each native 352×288 I420 sequence
from the [Xiph test collection](https://media.xiph.org/video/derf/).
For every GAL/SHF file the harness walks the expected packet order
independently, verifies CRCs and full consumption, and accounts for
all headers, display filters, codec payloads and termination.
For all 48 repacked files it checks the original parent bytes after
unpack and identical displays. Every SHF14 display was reproduced by
the portable build. In total: 96 Gale-family and 24 external full-file
decodes, plus 12 portable comparisons. Neither the external settings
nor these short clips represent all content or the best possible
codec performance.
