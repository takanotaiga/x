# F1: encoder-only transform frontier, frozen gate

Test on new native CIF content only after the code and gate are frozen.
This is a screen, not a retest of the demo or the earlier Fork inputs.
The only pre-gate codec exercises here use synthetic data. The repository
version is 641fb72897758519af90fac26280f1d3b71e4557.

Hypothesis: saving a single coefficient path at each zigzag position
loses future context information and assumes frozen probabilities.
Retain distinct capped AC count and activity states. Include each
position with |coefficient| at least a third of its step. Allow positive
magnitudes one below, at and one above the nearest (retain original
sign, honor decoder limits), and zero. Reprice four lowest-cost terminal
states, the current quantizer answer and a skipped block with the evolving
GAL11 probability and range calculation. Keep incumbent on ties; bypass
blocks without eligible AC. Only change actual residual writes including
trial partitions; leave prediction shortlisting and the decoder syntax
alone. Use the unchanged decoder and existing refinement and packing.

## Measurements

* Source order: Xiph Derf container, football (b), waterfall, first
  nine frames from each `y4m/NAME_cif.y4m`. Strip Y4M framing only.
  Native 352×288, planar 8-bit 4:2:0; preserve header cadence. This is
  one complete anchor interval, not a long clip. No scoring the held-out
  inputs before the freeze, changing the tested set on a loss, replacing
  a missing source or adding points retrospectively.
* Four ladders of ordinary lossy streams per input. Gale stock GAL5,
  9, 11, 12, 13 and 14 vs experimental GAL11 and the unchanged post
  stages GAL12–14 applied to those experimental bases; both use Q
  14, 22, 34, 50. FFmpeg libaom-av1 CPU 3, 16-frame lookahead, CRF
  20, 32, 44, 56, and x265 slow CRF 16, 24, 32, 40, single-threaded
  (no optional x265 version SEI). Same input bytes each time; no
  scaling, audio or sidecar. Compare whole independently decodable
  elementary files, all syntax, filters, headers and checksums included.
  No speed ranking or free base streams.
* Decode all points individually; require the full exact frame count
  and geometry. Experimental streams must also decode byte-identically
  with the **unpatched** native and portable decoders. Require GAL13
  and GAL14 to reconstruct identically to the corresponding 11 and 12,
  and to unpack back to the exact source stream. Separately verify
  stock and patched `encode-best 0` outputs match and both stock
  decoders reproduce the source byte for byte on all clips. The new
  lossy mode itself rejects Q=0. Never include lossless controls in
  finite-distortion interpolation.
* For each clip separately, score pooled I420 PSNR (dB) and SSIM All
  using the repo's FFmpeg pipeline. For each metric and family, take
  the union of its decoded points, retain the smallest file at exact
  ties, remove rate-dominated points. Interpolate natural log bytes
  linearly in score between adjacent surviving points, **not** in Q
  or CRF. These ideal envelopes are not a deployed selector or jointly
  matched points. Require at least three surviving points per family
  and a common four-way interval spanning at least 2 dB and 0.020 SSIM.
  Reject missing overlap, never extrapolate. Split at the union of
  knots and at AV1/HEVC intersections. Integrate log-rate differences
  by trapezoids over the common interval, divide by its width and
  exponentiate. External reference is the lower of AV1 and HEVC at
  each score, not simply the smaller mean.
* Advance only if the experimental curve saves **at least 8% vs stock
  and 10% vs the external envelope on every clip for both metrics**,
  with every decoder check passing. Otherwise reject; a local
  coefficient-objective improvement does not certify a global gain.

Base build and runner hashes are fixed before network acquisition.
Verify the input hash list before reusing private data. Network faults
may be retried for identical sources. Keep all source and stream bytes
private. Publish only code, hashes and numeric results.
