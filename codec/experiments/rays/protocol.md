# Rays: fixed spatial-child screen

Gale tests a fixed set of 13 8×8 directions or planes. This experiment
addresses **only** 8×8 luma children with their own spatial mode,
either angular() or a spatial winner in split_motion(), with both
causal boundaries available. No temporal re-search, no extra reference,
no new transform. Test one geometry rule. Do not modify the codec if
the local trial cannot plausibly move total rate.

Estimate a continuous edge slope in each reconstructed 8×4 boundary
strip. For every 2×2 cell let g be the sum of its two tangential first
differences, h the sum of its two inward differences. Use slope
clamp(round(32 Σgh / (4096 + Σgg)),−64,64) in Q5. On each side,
transport its closest line along this slope to the pixel at inward
distance d, sampling linearly at tangent index + d×slope and clamping
to the known eight samples. Try these four alternatives: top ray,
left ray, inverse-distance blend and equal blend with the original
predictor after inverse-distance blending. No learned parameters and
no access to undecoded neighboring regions. Keep all original mode
syntax, including the child direction, for all candidates.

For each alternate and the original predictor, re-encode the residual
at stock Q, activity and original base probabilities. Replay the
synthetic bins through the exact packed boundary model from the
unchanged prefix; restore all touched weights, counters and histories.
Verify the original trial reproduces the observed reconstruction,
coefficient count and packed fractional rate. Require pre-restoration
SSE of each accepted 8×8 alternative to be no worse than the original.
Choose the cheapest such improvement after charging two bits for the
ray choice. Separately pay one decision bit per eligible child, 16
profile bytes, and 13 bytes plus seven padding bits per picture. All
unaffected original file bytes remain charged. Also measure the
optimistic exposure if all eligible residuals and their direction
syntax could vanish for free. This diagnostic is conditional on the
observed path, not a bound for other architectures.

Stock f341ce9c8fd896ec0fb2894af0e9146f03a8ddc4. First nine native
352×288 I420 pictures from Xiph Derf husky, mother_daughter, students,
in that order. These inputs have not been scored in the previous
experiments. No source substitutions or tuning. Complete GAL14
(encode-super → refine → repack) Q14/24/42/72, libaom CPU3 lag16
CRF20/32/46/60 and HEVC x265 slow info SEI off CRF16/26/36/46.
One thread per codec. Check file sizes, unpacks against GAL12, packet
order/CRCs, native and portable meter outputs and all decoded displays.

For measured PSNR average and SSIM All separately, compare actual
files plus the two conditional estimated rates (assume unchanged
display quality). Remove dominated observations, require at least
three Pareto knots on each curve and common support ≥2 dB or ≥0.020.
Integrate piecewise-linear natural log bytes on that interval without
extrapolation; exponentiate mean differences relative to GAL14. Require
≥12% free and ≥8% charged saving on every clip at both scores. Stop on
failure; only after a pass would a real format and frozen independent
transfer be justified. Neither local SSE nor frozen entropy prices
account for drift into future coding, restoration or display.
