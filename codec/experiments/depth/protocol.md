# Depth: spatial versus reset-interval test, before scoring

**Question**: does the ordinary lossy gap exist in the one-picture
case, or emerge primarily from how much is saved from one to nine
and then 27 pictures without a reset? Does a fully signaled reset
schedule have credible double-digit potential on this menu? This is
not another local basis or predictor test.

Source headers checked, no pixels scored. First 27 frames of Paris
CIF 352×288 and Carphone QCIF 176×144 from Xiph Derf, both 30000/1001
I420; no resampling or cross-resolution pooling. Paris had been named
as a possible reserve but not scored in prior tests. Keep other inputs
reserved. Stock 8ebbd68d7189f3636ab7794ddbb18ad18225fdef, GAL14
encode-super → refine → repack Q10/20/40/80. FFmpeg libaom CPU 3
lag 16 CRF16/32/46/60, x265 slow info SEI off CRF14/24/36/46.
One codec thread; no imposed internal keyframe placement.

For every setting independently encode and decode the **same** 27
pictures as 27 × 1, 3 × 9 or 1 × 27 complete elementary streams.
No cross-chunk frames, entropy history or filters. Within a stream,
native settings including natural keyframes remain active; reset
interval is not a forced common B-frame structure. Use a common
length-prefixed bundle: 24-byte DPT1 header and eight bytes per
independent stream (frame count and length). Include every byte of
every stream plus this framing. Parse the bundle itself, require exact
consumption and a 27-picture display. For Gale check CRCs, roles and
unpack byte identity. Also report sensitivity to counting elementary
files alone. No model changes, private source demo or published media.

Measure FFmpeg PSNR average and SSIM All independently on the joined
native display. Verify PSNR from exact pooled sample SSE. Remove
dominated points, integrate piecewise-linear natural log bytes on
common support of **all nine fixed curves**, minimum three Pareto
knots each, ≥2 dB and ≥0.020 SSIM, no extrapolation. Relative change
= exp(mean log difference)−1. With g_k, e_k the mean logs for Gale
and one external at interval k, decompose g27−e27, in log units:

* standalone component g1−e1;
* differential 1→9 change (g9−g1)−(e9−e1);
* differential 9→27 change (g27−g9)−(e27−e9).

Positive is unfavorable to Gale. Repeated headers, startup, learned
contexts, filtering, lookahead and native rate control are included.
This identifies observed operating differences, not a pure motion
ablation or a causal attribution to one internal codec feature.

**Finite reset scheduler.** Enumerate 4 long files or a product of
three nine-picture groups. For each group choose one independent
nine-picture stream or nine standalone pictures at a shared setting
within that group, each with four possible Qs. Total 4+8³=516.
Every menu item pays the same 24 bytes plus eight per chunk, all
elementary headers and termination; no other selector is necessary.
Pool integer SSE and average three equal-length group SSIM scores
(FFmpeg rounds to six places); check the fixed combinations against
the original aggregate. Keep direct best-byte matches at each of
four long-file targets. Also compute the lower convex chain of
(score, log charged bytes) for these 516 points and the 12 fixed
settings; favorable interpolation, not a guarantee of an attainable
intermediate file. Compare them on the fixed common interval.
Advance only for **>10%** matched savings vs that fixed chain
**and** fixed long curve on every source at both metrics. Otherwise
stop this architecture. This only tests the specified menu, not
arbitrary reference schedules or additional inter modes.
