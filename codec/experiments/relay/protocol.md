# Relay: pre-encode screen for reuse of reconstructed YUV patches

**Question.** Can copies from previously decoded pixels replace enough
**whole residuals** to pay for a new mode? This differs from the prior
D1 test of exact 64-level spectral phrases. There is no old-input
parameter fitting. Do not implement a new stream until the screen passes.

Use unmodified GAL14 from f341ce9c8fd896ec0fb2894af0e9146f03a8ddc4
at Q14/24/42/72 (encode-super, refine, repack), libaom CPU3 lag16
CRF20/32/46/60 and x265 slow info SEI off CRF16/26/36/46. One thread
per encoder, no audio, first nine native CIF I420 frames from each
Xiph Derf bridge_far, pamphlet and sign_irene, in that order; no
substitution. Independently decode every file and score full displays,
verify GAL14 unpack against GAL12, CRC/packet walk and metered output
against the stock display. Native and portable meters must agree.

**Dictionary.** Use all non-skipped 16×16 and 32×32 records, YUV jointly,
whenever the dictionary is nonempty. There are 11×9 complete regions
of 32×32 in each picture. Insert a copy of each into a 512-entry ring
only **after** that entire region is reconstructed, before in-loop
restoration, even for split or skipped regions. Never reset across
pictures. A decoding order of 0,8,4,2,1,3,6,5,7 exposes preceding
regions of the same picture and multiple past coding references. No
sibling of the current region is visible. Test every cache slot and,
for 16×16, all nine subpatches at luma offsets in {0,8,16}².

For each patch add an integer constant per plane, minimizing SSE
under the constraint all corrected samples are in 0…255 without
saturation. Round the source minus reference mean to nearest with
ties toward zero, then clamp it to [−min_ref,255−max_ref]. No other
residual. Encoder-only error tests may see source pixels. A candidate
is acceptable if each plane's SSE is no greater than stock **before**
restoration. Select the cheapest accepted shift tuple; earlier scan
wins ties. Its signaled bin length per shift d is the Elias gamma
length of 1 + 2|d| − [d<0]. Keep the original motion, merge and mode
headers, including non-skip status. If the candidate costs less than
the actual residual span, credit the latter and charge:

* 9 raw bits for the slot, plus 4 for a 16×16 subpatch;
* three signed shift codes and 4 raw outgoing activity bits.

Always charge one flag per eligible record, 16 profile bytes and
13 bytes plus a seven-bit padding allowance for each of nine separate
picture records. Selectors replace the entire original YUV payload
after mode and skip, including child predictors when present. Before
and after each span, measure 8 × cursor advance + log₂(range ratio);
require agreement with an independent per-bin accumulation.

**Optimistic check.** Additionally allow any cache candidate with
non-increasing **pooled** YUV SSE and remove its full record, including
motion/mode except the enclosing 32×32 split decision. Grant these
hits for free (no flags, offsets, position or activity). This is an
optimistic exposure estimate for this frozen eligibility set, not a
codec and not a bound for general patch or residual coding.

For each metric separately, plot log complete bytes versus observed
PSNR average or SSIM All. Put both estimated curves at the **assumed**
unchanged stock display scores. Discard dominated points, require at
least three knots per curve and common overlap ≥2 dB or ≥0.020, and
integrate by linear interpolation without extrapolation. Exponentiate
mean log differences relative to GAL14. Build the prototype only if
every input at **both** scores has ≥12% optimistic and ≥8% charged
estimated saving. Otherwise reject and do not acquire a transfer.
Frozen future probabilities, cache contents, prediction references
and scores ignore drift; none of these estimates is a measured gain.
