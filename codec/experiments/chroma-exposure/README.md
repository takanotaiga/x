# C2: how much of the stream could cross-component prediction change?

**Stop before implementation.** On the existing 3840×304 ×33 GAL14 Q24
strip, all Cb and Cr coefficient syntax together accounts for only
**3.0784%** of the complete file. Even removing it for free misses a 5%
direct-rate screen. This is an accounting check, not an encoder result,
a claim about full-size exposure, or a bound on changing quality.

## Existing costs only

The idea was to predict chroma residual coefficients from colocated
reconstructed luma residuals, before the reconstructed chroma planes
feed later predictions. It would not be a display filter. For this
screen keep all non-chroma prices and the reconstructed samples fixed.

- In the [D1 aggregate table](../phrase-screen/stats.txt), add columns
  8–10 (presence and both old payload categories), across all layers.
  Bases 1800 and 2600 give 56,073.65 bits of 8×8 chroma.
- Bases 6200 through 11800 mix 16×16 luma and chroma. Subtract the
  [L1 mode 3](../lapped-screen/results.json) luma cost from their total:
  452,894.95 − 432,178.33 = 20,716.62 chroma bits. Both strip dimensions
  are multiples of 16, so the visible-tile check misses no luma here.
  The remaining 17,976 groups agree with two 16×16 chroma transforms
  per 32×32 luma transform: exactly half the large luma group count.
- Combined: 76,790.27 fractional bits out of 2,494,480, including
  presence, DC, AC and signs. Retaining just the small chroma presence
  bins would lower the opportunity to 2.116%. Alternatively, charging
  one raw switch per two-plane coded unit (34,562) and 16 extra header
  bytes leaves 1.688%, even before paying for corrections. These are
  separate illustrations, not actual new syntax.

## Why VMAF alone cannot assess the color change

A **different**, [full native 104-frame measurement](../chroma-stream/native-cqa.json)
has identical Y planes before and after CQA1. Its
`vmaf_4k_v0.6.1` score stayed at 99.279896, while pooled PSNR moved
from 39.837878 to 39.939096 dB and SSIM from 0.972343 to 0.974389.
[Netflix describes v0 as using luma features](https://netflixtechblog.com/vmaf-v1-good-is-not-good-enough-60d7e4244ea8).
Use Cb and Cr SSE/PSNR and SSIM separately, and verify Y independently.

For I420's 4:1:1 sample counts, the chroma share of total squared error
is `1 − (2/3) × 10^((PSNR_all − PSNR_Y)/10)`: about 9.31% on native
GAL14. With exactly this Y and perfect Cb and Cr, pooled PSNR would
be 40.26218 dB and sample-weighted SSIM 0.979391. Those are fixed-Y
quality limits from rounded metrics, **not** a prediction of rate gains.

Run `python3 -B check.py` here. It uses only previously published
aggregate counters, protocols and metrics; no media, fitting, or decoding.
