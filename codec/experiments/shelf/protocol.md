# Shelf: multiscale anchor references, before real inputs

## Stage 0: is the budget large?

Recompute from the existing support-map tier-0 bins on the 3840×304
33-frame Q24 strip. They price actual GAL14 intervals against all 311,810
bytes. Only continue if I/P spectral families (group, DC, AC position,
magnitude and sign, not mode, motion or restoration) exceed 35% of file
size. This is exposure, **not** removable waste. Unmodified codec source
at 8fe19e91b569fbaee1bc41354b99ae2618623a16 has the same SHA-256.

## Hypothesis

Causal angular intra and previous-only matching can leave expensive
low-frequency errors. Bill one half-width, half-height picture directly
before each I or P, Y/U/V 2×2 rounded box means, lower layer coded with
its own GAL11 prediction loop and entropy history, Q step max(12,6Q).
An anchor at the smaller scale has one previous smaller reconstruction
unless it is the first. Expand that *decoded* canvas by centered cubic
interpolation, then code a full-sized correction using the stock region
search with the canvas in its reference list. The first picture sees
only the canvas. Later anchors see both the previous full anchor and
the current canvas, unit vector scaling both directions. Keep full-size
anchor step max(12,11Q), B hierarchy and filters. The smaller layer
participates in repacking too; no inference from uncoded source frames
during decode. Distinct format, **no per-input escape to the stock file**.

## Gate

Use the first **17** native CIF I420 frames of Xiph Derf flower, highway
and silent (two complete 8-step intervals). Prior Fork, Frontier and
Wedge sources are excluded. If all six metric/clip tests pass on
development, freeze unchanged code, rates, gate and protocol again
**before** acquiring transfer: husky, bridge_close, paris, same geometry
and length. No substitution, no retuning, reject a stage on a failed
test. Do not acquire transfer after a development failure.

Measure complete standalone files using fresh decodes:
stock GAL14 and Shelf SHF14 (encode-super → refine → repack) Q
14, 22, 34, 50. Include both unpacked GAL11 and GAL12 and packed GAL13
as additional stock controls. Unpack back to the corresponding parent
and verify decoded bytes across repacking, including SHF. For each
SHF14 also verify portable decode. Count fixed header and every
length/CRC/payload (canvas, full anchor, B, delayed display) and require
an independent walk to exhaust the file. FFmpeg libaom CPU3 lag 16
at CRF 20/32/44/56, HEVC x265 slow info SEI off at CRF 16/24/32/40;
one codec thread. Decode elementary files to I420. No audio, metadata,
raw input or streams in the published evidence. SHF does not support
lossless coding. Reject Q=0; stock encode-best stays untouched.

For FFmpeg PSNR average and SSIM All independently, eliminate dominated
points and compare SHF14, GAL14, the pooled GAL11–14 lower-rate envelope,
AV1 and HEVC. Require ≥3 Pareto points each and common support of at
least 2 dB and 0.020 SSIM. Integrate piecewise-linear natural log
total bytes over the intersection using all knots, then exponentiate
mean differences. No extrapolation. At **both** metrics on **each**
development input require ≥8% smaller vs both Gale controls and no
regression vs either external; otherwise stop. On transfer require
≥10% smaller vs each control. Neither sparse-curve comparison nor the
short inputs would by themselves establish perceptual or broad wins.
