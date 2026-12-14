# Depth: does Gale fall behind mainly as prediction histories grow?

**No, not on these two development clips.** Even resetting every
picture, Gale needs 35.93–62.61% more bytes than AV1 and 21.10–28.68%
more than HEVC at matched scores. At 27 pictures the deficits are
52.35–78.67% and 27.83–36.45%, respectively. Investigate the cost of
standalone coding and startup before attributing the gap to refresh.

**Stop this reset-scheduling route.** The finite menu added no savings
over the fixed convex chain and produced no smaller match at any of 16
direct targets. The frozen gate required >10% savings against both the
fixed chain and the 27-picture curve for each input and metric. No
codec changes, no transfer test, no claim about all possible schedules.

## Gale file size relative to each native comparator

Positive values mean **larger** files. Column numbers are the maximum
pictures per independent file; scores match separately on common
support. The last column drops only the common bundle framing.

| Input | Metric | Comparator | 1 | 9 | 27 | 27 elementary only |
|:--|:--|:--|--:|--:|--:|--:|
| Paris | PSNR | AV1 | +35.93% | +50.69% | +56.41% | +56.47% |
| Paris | PSNR | HEVC | +21.10% | +23.99% | +30.16% | +30.20% |
| Paris | SSIM | AV1 | +42.58% | +69.38% | +78.67% | +78.78% |
| Paris | SSIM | HEVC | +24.08% | +26.24% | +36.45% | +36.51% |
| Carphone | PSNR | AV1 | +53.20% | +60.31% | +52.35% | +52.66% |
| Carphone | PSNR | HEVC | +28.68% | +30.39% | +27.83% | +28.04% |
| Carphone | SSIM | AV1 | +62.61% | +82.80% | +78.01% | +78.56% |
| Carphone | SSIM | HEVC | +28.04% | +26.38% | +30.42% | +30.66% |

## What the reset experiment measures

Every row uses all 27 source pictures in display order. No crops or
rescaling. Use independent files, resetting the entire codec every
**1**, **9** or **27** pictures. Native internal keyframes, reference
search, B structure, rate control and lookahead remain enabled. In
particular 27 does not force either external encoder to use a common
GOP shape. The standalone column includes header cost, initialization
and cold entropy models. Changes at longer intervals include filter
training, amortization, temporal prediction, native encoder decisions
and reference refresh. They do **not** isolate motion estimation.

The experiment covers the first 27 pictures of two public sequences
from [Xiph](https://media.xiph.org/video/derf/): Paris CIF (352×288)
and Carphone QCIF (176×144), 30000/1001, 8-bit I420. Paris was
previously named as a possible reserve, not scored. The comparison
is within each input; no averaging between resolutions and no
extrapolation to full-length, 4K or other content.

The stock GAL14 path is `encode-super` → `refine` → `repack` at
Q10/20/40/80. FFmpeg libaom CPU 3 lag 16 CRF16/32/46/60 and x265 slow
CRF14/24/36/46, info SEI off. One codec thread per encoder. Sum
**complete** files, including all length fields, sequence headers,
termination and filter payloads. The same outer bundle is used for
every codec. In little-endian order:

* 24 bytes: `DPT1`, codec ID (0 Gale, 1 AV1, 2 HEVC), zero reserved
  byte, three uint16s (width, height, total pictures), three uint32s
  (rate numerator, rate denominator, stream count).
* Each record: uint32 picture count and uint32 payload bytes, then
  the complete unmodified elementary file. No hidden index or external
  schedule. The bundle overhead is 240, 48 or 32 bytes respectively.

The harness builds each bundle in memory, parses it and independently
decodes every member to a fresh display. It checks the joined 27-picture
length, all Gale packet roles/CRCs and exact GAL12 recovery after unpack.
Every measured PSNR average is checked against **integer pooled SSE**,
not averaged frame PSNR. SSIM All is measured across each joined display.
For the schedule analysis, combine exact nine-frame errors and use the
mean of three equally long group SSIM values, checking fixed settings
against the joined display to within 0.0000015. FFmpeg outputs are
rounded to six decimals.

## Reading the decomposition

For each clip and metric, discard dominated points, intersect the nine
measured ranges and integrate piecewise-linear log bytes over the
common interval. No extrapolation or same-CRF comparisons. Negative
percentages favor Gale. For each comparator let dₖ be mean log(Gale)
minus mean log(comparator) with reset interval k. The contributions
in the second table are 100d₁, 100(d₉−d₁), 100(d₂₇−d₉). They sum to
100d₂₇ before rounding; the corresponding ordinary percentage is
100(exp(d₂₇)−1). The elementary-only sensitivity uses the same interval
but removes just the outer test bundle, **not** native headers.

| Input | Metric | Comparator | Standalone | 1→9 | 9→27 | Long total |
|:--|:--|:--|--:|--:|--:|--:|
| Paris | PSNR | AV1 | +30.70 | +10.31 | +3.72 | +44.73 |
| Paris | PSNR | HEVC | +19.15 | +2.36 | +4.86 | +26.36 |
| Paris | SSIM | AV1 | +35.47 | +17.23 | +5.34 | +58.04 |
| Paris | SSIM | HEVC | +21.57 | +1.73 | +7.78 | +31.08 |
| Carphone | PSNR | AV1 | +42.66 | +4.53 | -5.09 | +42.10 |
| Carphone | PSNR | HEVC | +25.22 | +1.32 | -1.98 | +24.56 |
| Carphone | SSIM | AV1 | +48.62 | +11.70 | -2.66 | +57.66 |
| Carphone | SSIM | HEVC | +24.72 | -1.31 | +3.15 | +26.56 |

The standalone term accounts for 61.1–72.6% of the long log gap on
Paris and 84.3–102.7% on Carphone. Above 100% means that the temporal
terms partially offset the standalone disadvantage. The incremental
9→27 term ranges from −5.09 to +7.78 log points and changes sign
between inputs. This is not a consistent long-history failure.

## Finite reset schedule

Compare a 27-picture continuous stream at four Q settings with every
combination of three independent nine-picture groups. In each group
choose a single stream or nine individually encoded pictures with one
shared Q inside the group. Four Qs give eight options per group:
4 + 8³ = **516** billed possibilities per input. The alternatives
use actual independent files and measured group displays. No hidden
group selector is needed: record counts, lengths and codec headers
already identify the layout and Q. This is an **offline opportunity
test**, not a deployed online selector.

Use the lower convex chains of (quality, log charged size) for the
516 options and the 12 fixed settings. This favors the scheduler by
letting it interpolate, not just choose a realizable operating point.
The 27-only comparator keeps the original piecewise-linear rule. The
direct column counts the four measured long-file targets where
some menu option achieved the same or better score with fewer bytes,
at reported precision. Neither interpolation nor the separate scores
establish simultaneous perceptual equivalence.

| Input | Metric | Shared interval | Menu vs fixed chain | Menu vs 27 | Direct matches smaller |
|:--|:--|:--|--:|--:|--:|
| Paris | PSNR | 31.026696–41.493864 | +0.00% | -8.74% | 0/4 |
| Paris | SSIM | 0.908402–0.983868 | +0.00% | +0.00% | 0/4 |
| Carphone | PSNR | 33.136592–42.155304 | +0.00% | +0.00% | 0/4 |
| Carphone | SSIM | 0.929306–0.982533 | +0.00% | +0.00% | 0/4 |

The apparent −8.74% on Paris PSNR is an interpolation effect. The
convex chain joins the original long Q80 (13,683 bytes, 28.7833 dB)
and Q10 (134,799 bytes, 41.4939 dB) endpoints across the interval.
No new reset layout is needed to draw that line. Giving the fixed
settings the same interpolation removes the apparent benefit.

## What could a later-P-only improvement buy?

Long Gale stream bytes including all framing. The first P is at
zero-based display index 8, later P pictures at 16, 24 and 26;
there are 22 B pictures. Display is the refinement payload with its
record framing.

| Input | Q | I | First P | Later P | B | Display | Header + framing | Full bundle |
|:--|--:|--:|--:|--:|--:|--:|--:|--:|
| Paris | 10 | 29,412 | 12,515 | 29,035 | 60,026 | 3,763 | 48 | 134,799 |
| Paris | 20 | 18,591 | 6,543 | 15,582 | 25,459 | 2,525 | 48 | 68,748 |
| Paris | 40 | 10,568 | 3,109 | 7,684 | 9,440 | 1,515 | 48 | 32,364 |
| Paris | 80 | 5,280 | 1,195 | 3,101 | 3,708 | 351 | 48 | 13,683 |
| Carphone | 10 | 5,314 | 2,696 | 6,371 | 11,721 | 1,503 | 48 | 27,653 |
| Carphone | 20 | 3,090 | 1,382 | 2,949 | 4,085 | 351 | 48 | 11,905 |
| Carphone | 40 | 1,673 | 608 | 1,178 | 1,521 | 351 | 48 | 5,379 |
| Carphone | 80 | 785 | 260 | 501 | 788 | 351 | 48 | 2,733 |

Later P records occupy 18.33–24.77% of these complete bundles. If a
change only shrank those records, keeping every other byte and the
quality scores fixed, even a 10% total cut would need to remove
40.37–54.55% of their bytes (0.1 × bundle / later P), before paying
for any new selectors. That is a conditional budget calculation, not
a bound on a redesign that also improves residuals in other pictures.

## Checks and reproduction

The [frozen protocol](protocol.md), build, helpers and analysis are
covered by [the manifest](freeze.sha256), SHA-256
`44957001ee22101c39f49784471d3306db0855c902704f9795a5cbb25d0b0ae0`.
[Aggregate evidence](evidence.json) includes member lengths, bundle
and display hashes, scores and error totals. No footage, coded
payloads or private files. From the root, replay without media:

```sh
e=codec/experiments/depth
sha256sum -c "$e/freeze.sha256"
python3 -B "$e/compare_depth.py"
```

For a full remeasurement on private scratch (original system Linux
x86-64, GCC 14.2 and FFmpeg 7.1.6; library choices affect the bytes):

```sh
d=$(mktemp -d)
mkdir "$d/build"
sh "$e/build.sh" "$d/build"
python3 -B "$e/measure.py" acquire "$d/build/stock" "$d/dev"
python3 -B "$e/measure.py" measure "$d/build/stock" "$d/dev"
python3 -B "$e/compare_depth.py" "$d/dev/evidence.json"
```

The 72 bundles cover 744 independently encoded elementary files:
two clips × three codecs × four settings × (27 + 3 + 1) members.
The experiment therefore charges a real reset, not an estimate from
trimming a long file or assigning B-packet costs to display indices.
