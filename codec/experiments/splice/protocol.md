# Splice: committed test design before real inputs

One spatial representation per eligible residual. Existing Gale uses
a whole-block DCT. L1 lifts one seam but keeps four spatial tiles, T1
lifts in time, and Shelf bills both a coarse picture and a full
resolution correction. Here the alternative is a critically sampled
integer pyramid **instead of** the DCT of the whole residual. Try
both inside region search, preserve the original on exact ties.
Only 16×16 and 32×32 transformed planes are eligible; no modifications
to 8×8 blocks, raw Q=0 or bounded error formats. This research fork
rejects Q=0. The stock tree remains unchanged.

Pair odd and even samples into differences and rounded midpoints.
Apply three integer cross-pair shears that target cancellation of
linear slopes. Split rows then columns, recursively splitting only LL
until its size is 8. Transform 8×8 leaves with the same integer cosine
basis as stock, correcting factors of two for band energy. Keep the
stock 8×8 spectral code, Q ladder, lambda, tier and restoration. The
decoder derives no decisions from source pixels. Test exact inverse of
the *integer split* separately; DCT rounding and quantization are lossy.

The selector is an arithmetic bin conditioned on size, temporal/spatial
prediction and local activity. Price both trials from exactly the same
range, carries and contexts including that bin. Use actual SSE after
inverse and clipping, plus lambda times arithmetic cost, in the base
stream. Charge **all** bytes of the final packed files. For diagnosis
only, subtract the measured final selector price (8×cursor advance
+ log2(range before/range after)) from each SPL14 file. Integrate
that fixed-history thought experiment on the primary common intervals
only if all four rate knots remain monotone. It is not a decodable
file or a general bound. No other cost deletions.

Frozen stock at f54ab84bd215f312e96aab4e566f92fd46028bcf. Use the first
nine native CIF I420 frames of Xiph Derf bowing, hall_monitor and mad900.
No cropping, subsampling, substitutes or reuse of prior scored clips.
Only after passing every gate below may a transfer begin: freeze again
with identical parameters on mother_daughter, students, bridge_far.

* Entire GAL11–14 and SPL11–14 files Q 14, 22, 34, 50. Verify independent
  decode and packet boundaries/CRC, identical unpacks and repacked
  displays and portable SPL14 displays. libaom CPU3 lag16 CRF 20/32/44/56
  and HEVC x265 slow info SEI off CRF 16/24/32/40, one codec thread.
* Independently for PSNR average and SSIM All on native decoded I420,
  discard dominated observations, integrate piecewise-linear log bytes
  over common support of SPL14, GAL14, the pooled GAL11–14 Pareto sample,
  AV1, HEVC. Require ≥3 Pareto points per curve and at least 2 dB and
  0.020 score widths, no extrapolation. Report exp(mean difference)−1.
* Development requires ≥8% lower rate than GAL14 and pooled Gale with
  no regression vs either external on **every** clip/score; transfer
  requires ≥10% smaller than each control on every comparison. Stop
  on failure. Do not reselect settings after scoring.
