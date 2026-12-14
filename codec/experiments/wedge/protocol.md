# W1 development screen, before media acquisition

A GAL11/14 temporal block predicts from its earlier or later reference,
or an equal average. Could a soft occlusion boundary substantially
reduce B-frame residuals? Assess that route **before** adding stream
syntax or changing the decoder. Prior tests of forward anchor meshes
and joint temporal volumes are different experiments.

**Inputs.** Nine native 352×288 I420 frames each from Xiph Derf
`news_cif`, `soccer_cif` and `tempete_cif` Y4M prefixes, in that order.
No resize, resampling, changed cadence or substitution. This development
set is separate from Fork and F1. Use stock code at
`69ea5696b78d6847064e8221568825709b537fdf`. GAL14 via `encode-super`,
`refine`, `repack` at Q 18, 26, 38. FFmpeg libaom CPU 3 lookahead 16
at CRF 20/32/44/56 and x265 slow, info SEI off, CRF 16/24/32/40,
one codec thread. Measure full elementary files via separate decodes.
Check GAL14 unpack against GAL12 and instrumented display against stock.

**Eligibility.** Only non-skipped 16² (mode 2 or 3) and 32²
(full joint) luma residual spans on frames 1–7 with one or both
temporal predictors. No child motions, spatial, skip, unfinished tiles,
chroma, I/P, restoration or display syntax. Keep every signaled vector,
partition and all unrelated costs. Derive a missing opposite vector by
the codec's temporal scaling with reversed direction. Use the stock
six-tap endpoint samples on both sides. Require the original prediction
reproduced exactly. Try the existing predictor and 26 alternatives:
24 soft masks (eight directed normals × three offsets), and two flat
quarter blends. For a pixel at x,y in width n the earlier-reference
weight in eighths is clamp(4 + nx(2x+1−n) + ny(2y+1−n) − k n/2, 0, 8),
where (nx,ny) is any nonzero pair from {−1,0,1}² and k in {−1,0,1}.
Blend with nearest integer rounding. Only the encoder-side score sees
the source, never the two motion-compensated endpoint predictors.

**Accounting.** For each eligible tile measure b residual bits as
8 × cursor advance + log₂(initial range / final range) on the actual
GAL14 decode. Check against independently summing every bin price.
Compare three hypothetical complete rate curves at the same **assumed**
display quality as stock. No actual modified reconstruction is measured.

1. Free deletion: subtract all b with no signaling cost. Diagnostic only.
2. Ideal: if b > 5, credit b−5 bits, otherwise zero. Assume perfect free
   prediction of selected residuals and no changes to future prices.
3. Energy proxy: S = original prediction SSE, T = best including
   unchanged, D = original pre-restoration reconstruction SSE and
   A = pixel count. Credit max(0,min(b, A/2 × log₂((max(S,D)+A) /
   (max(T,D)+A))) − 5). The floor at D reflects fixed distortion, +A
   regularizes by one sample level squared per pixel. This simple
   Gaussian approximation ignores spectrum, dependencies and rate
   steps. It is neither a bound nor a compression claim.

Both charged cases pay one enable flag per eligible tile whether
used or not, five bits per selected predictor already deducted above,
a 16-byte profile header, and one separate 13-byte framing record
plus a seven-bit padding allowance in each of seven B pictures.
No negative-gain file is silently replaced by the original.

**Gate.** For PSNR average and SSIM All separately, compute natural log
bytes vs measured score, discard dominated points, interpolate linearly,
integrate on the common interval of all six curves by trapezoids and
exponentiate the mean difference from GAL14. No extrapolation. Require
at least three retained points per curve, 2 dB and 0.020 overlap,
and at least 12% ideal and 8% proxy savings on **each** clip at **both**
metrics. Otherwise reject before building an alternate format. If
successful, require a further frozen independent transfer with real
complete files before making even a local rate claim. No transfer on
these clips or previously disclosed F1/Fork inputs.
