# W1: how much can an occlusion mask buy?

**Reject before implementing a new format.** On soccer, trying soft
edges between the two motion-compensated references cut squared luma
prediction error by 21.63% on eligible blocks. But those residuals
account for only 6.63% of the complete file at matched PSNR in the
free-deletion estimate. Even eliminating them perfectly, with no
signaling, misses the 12% ideal-opportunity gate.

This is a **development screen**, not a new codec, encoder or measured
bitrate reduction. The observer changes no reconstructed samples.
Only GAL14, AV1 and HEVC were actually encoded and decoded. No transfer
set was opened. The regular codec is unchanged.

## What the meter measures

Ordinary GAL11/14 inter prediction offers one temporal reference or
their equally weighted average. A moving foreground against a detailed
background need not have one correct blend across the entire tile.
W1 tries 24 oriented soft boundaries and two quarter blends. It keeps
the signaled motion, deriving the opposite endpoint for single-reference
modes from temporal distance and the signaled vector. It verifies the
baseline predictor at **every eligible pixel** against the real decoder.
Only the scoring step sees the original, never the endpoint construction.

Only complete, non-skipped, unsplit **prediction** regions of 16×16
or 32×32 luma on B pictures are eligible. A 16×16 prediction can have
four 8×8 transforms. Child prediction, skips, spatial tiles, I/P,
chroma, motion bits, filters and file framing are not eligible.
The [observer](meter.hpp) prices the actual coded luma span through
the arithmetic decoder, checking the sum of individual bin prices
against byte advancement plus the log range change.

| Prefix | Eligible tiles | Already mixed | Predictor SSE reduction | Proxy selections | Of which soft edges |
|:--|--:|--:|--:|--:|--:|
| news | 102 | 39 | 4.89% | 39 | 18 |
| soccer | 716 | 281 | 21.63% | 281 | 167 |
| tempete | 1,481 | 427 | 3.59% | 427 | 219 |

Counts and squared errors pool all three Q settings per clip. The
SSE reduction uses the lowest-error prediction including the original,
**before** coding a correction or charging a selector. Proxy selections
pass a five-bit per-choice threshold. A prediction improvement is not a
reduction in final decoded distortion.

## Complete-file accounting

Nine native CIF 352×288 I420 pictures per source, one anchor interval.
GAL14 Q 18/26/38, libaom CPU 3 CRF 20/32/44/56, x265 slow CRF
16/24/32/40. All 33 elementary streams were independently decoded;
all nine stock and metered outputs matched exactly and all nine GAL14
streams unpacked to the original GAL12 bytes.

Each entry is percent change **relative to GAL14**. Negative is smaller.
Integrate linearly interpolated log bytes over each common score interval;
PSNR and SSIM are evaluated independently, not as a joint match. No
extrapolation. See the [pre-acquisition gate](protocol.md) and
[33 observations and nine ledgers](evidence.json).

| Prefix | Score | Interval | Free deletion | Ideal, charged | Energy proxy | AV1 | HEVC |
|:--|:--|:--|--:|--:|--:|--:|--:|
| news | PSNR dB | 36.436–40.547 | −1.80% | −0.57% | +0.82% | −34.53% | −17.94% |
| news | SSIM All | 0.951722–0.971638 | N/A | N/A | N/A | N/A | N/A |
| soccer | PSNR dB | 32.983–37.390 | −6.63% | −5.56% | −0.83% | −33.20% | −19.75% |
| soccer | SSIM All | 0.868883–0.949711 | −6.41% | −5.32% | −0.79% | −40.56% | −26.39% |
| tempete | PSNR dB | 32.272–36.394 | −11.01% | −9.62% | −0.10% | −30.13% | −13.73% |
| tempete | SSIM All | 0.921011–0.963249 | −10.54% | −9.13% | −0.07% | −39.64% | −15.33% |

The news SSIM span of 0.019916 is shorter than the required 0.020.
Even without that rejection, neither the 12% charged ideal reduction
nor the 8% proxy reduction was reached on **any** scorable interval.

* **Free deletion** credits every eligible residual bit. **Ideal**
  charges one flag per eligible tile, five bits per selected mask and
  additional profile and B-picture framing. Both assume perfect recovery
  at zero residual rate for selected blocks.
* **Energy proxy** caps a Gaussian log-variance saving by the observed
  span and charges the same syntax. For example soccer Q26 had 13,769
  eligible bits in 26,997 bytes, but the net proxy saving was only
  239 bytes. These three hypothetical columns assume the original
  decoded quality and unchanged downstream prices. They are not general
  bounds on a different frame structure, motion search or coding model.
* **AV1 and HEVC** are interpolated from measured complete files and
  measured output scores, not the hypothetical proxy. These short
  tests say nothing definitive about long clips, HD or other settings.

## Reproduction

From the repository root; replay with no media or network:

```sh
e=codec/experiments/wedge
sha256sum -c "$e/freeze.sha256"
python3 -B "$e/study.py"
```

Each `pictures` array follows B-picture display indices 1–7. Fields are
eligible, already mixed, selected, soft selections, pixels, original
prediction SSE, alternate prediction SSE, pre-restoration SSE, bins,
byte advances, fractional range term, summed bit price, proxy and ideal
credits net of five-bit selectors. The replay computes the remaining
tax and the full-file ratios.

For a separate private reproduction, use GCC 14.2 and FFmpeg 7.1.6
with libaom, libdav1d and libx265. Acquisition reads three Y4M prefixes
from the [Xiph Derf collection](https://media.xiph.org/video/derf/).
Do not publish the raw or coded media.

```sh
set -eu
e=codec/experiments/wedge
d=$(mktemp -d)
sh "$e/build.sh" "$d"
python3 -B "$e/run.py" acquire "$d" "$d/cif"
echo "191ada54b4f5c4f66572105c9f10d21d49e4f8fe00a8d8fd20f2cc4e781523fa  $d/cif/sources.json" | sha256sum -c -
python3 -B "$e/run.py" measure "$d" "$d/cif"
python3 -B "$e/study.py" "$d/cif/evidence.json"
cmp "$e/evidence.json" "$d/cif/evidence.json"
```

External package and compiler builds can affect exact digests. The
standalone observer command is `meter meter input.gal14 decoded.yuv original.yuv`;
it expects precisely these dimensions and nine raw frames. It is not
an independent decoder for new syntax.
