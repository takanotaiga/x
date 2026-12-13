# Gale: two experimental coding profiles

Gale is a self-contained C++20 video encoder/decoder for raw planar 8-bit
4:2:0 (I420, Y plane followed by U and V). It does not read or wrap any
existing video bitstream. The C++ standard library is the only runtime
dependency beyond the compiler's runtime; SSE2 accelerates motion-search
costs on x86 and has a scalar fallback.

```sh
g++ -O3 -std=c++20 -ffp-contract=off codec/xcodec.cpp -o xcodec
python3 codec/test_codec.py ./xcodec
# Same input, two different modes. Use separate input/output files.
./xcodec encode clip.yuv lossless.x 3840 2160 104 0
./xcodec decode lossless.x restored.yuv
cmp clip.yuv restored.yuv
# Optional exhaustive comparison of five exact profiles:
./xcodec encode-best clip.yuv smallest.x 3840 2160 104 0
./xcodec encode clip.yuv lossy.x 3840 2160 104 20
./xcodec decode lossy.x preview.yuv
```

Use `-march=native` for local benchmarking or `-DXCODEC_PORTABLE` to turn
off the explicit x86 SIMD kernel. Python is used only for smoke tests.
Width and height must be even. The encoder uses exactly the specified
number of leading frames and seeks within the input. A decoded frame is
always `width * height * 3 / 2` bytes. There are no row gaps.

The header records dimensions, count, codec version and Q. This is an
elementary video stream, not a MOV container. Frame order is preserved;
frame rate, timestamps, display rotation, color metadata and audio are
external. In particular, play the benchmark's raw reconstruction at 30 fps.
"Lossless" means identical *decoded I420 samples*, not recovery of the
source MOV file. Converting another sample format to I420 can itself lose
information.

## Q = 0: motion-conditioned reversible prediction

The codec does not assume a reference codec, a particular resolution,
camera or clip. Version 4 searches over all paths of one- to four-frame
anchor intervals using dynamic programming. For each possible interval,
it prices the endpoint and recursively bisected interior frames using
a sparse grid of native-resolution block matches, with a cap derived from
spatial prediction costs. Only the selected interval lengths enter the
stream, as entropy-coded bits in the checksummed anchor payload. The
search uses a ring of five pictures and reads the source a second time to
perform the actual encoding; tiny pictures skip the search. The cost is
an estimate, so it need not minimize actual bytes.

At encoding time, the encoder estimates a global translation from a
pyramid of reconstructed references, then chooses per-tile spatially
predicted motion. In version 2 and later,
a separable six-tap half-pixel grid and quarter-pixel averaging provide
both single-reference and bidirectional luminance predictors. Chroma uses
the corresponding fractional positions on its own grid.

Motion alone tends to change errors near occlusions, motion boundaries
and noisy detail. The encoder fits a separate family of local linear
filters *inside each picture and plane*. They predict a correction to
a causal spatial extrapolation using already reconstructed neighbors,
the current motion-compensated estimate and nearby deviations from it.
The class depends on local spatial curvature, temporal agreement and
grid position. The ridge-regularized fit is quantized before residual
coding. The resulting signed integer coefficients are carried inside
the stream: there is no learned model, sidecar, video metadata or
original-image dependency at the decoder.

Every difference between the resulting integer prediction and the actual
sample is range-coded, without discarding a residual. The decoder applies
the exact integer filter, decodes a signed correction and reconstructs
the original sample before the next prediction. Reversibility is not a
claim based on high PSNR: verify with `cmp` or SHA-256 after a separate
decode. Floating point is used to fit the filters, not to reconstruct
samples. The decoder accepts previous versions too.

### Optional integer probability mixer (version 7)

```sh
./xcodec encode-mix clip.yuv mixed.x 3840 2160 104 0
./xcodec decode mixed.x restored.yuv
cmp clip.yuv restored.yuv
```

`encode-mix` keeps the version 4 exact prediction and anchor search, but
models the nonzero flag, magnitude-greater-than-one flag and sign of each
sample correction with an online sum of log odds. Its integer updates
use observed bits and already reconstructed neighborhoods. Encoder and
decoder both start at zero; there are no weights to ship separately.
This mode adds decoding work. The default `encode ... 0` remains version 4.

The optional `encode-best` measures whole-stream sizes for all five exact
profiles (10, 7, 4, 2, 1), then encodes the smallest again. Keep the source
unchanged throughout all trial passes and the final encode. This comparison includes headers, frame
checksums and all coded model coefficients.

## Q = 1..255: transform coding

Higher Q generally spends fewer bits at lower quality. This is not a CRF
scale and a numeric Q must not be equated with another encoder's setting.
Use decoded quality measurements at multiple rates. The lossy path uses
eight-frame anchor intervals, bidirectional half-pixel motion, spatial
predictors, closed-loop reconstruction, and a fixed-point 8x8 DCT. It
searches a sparse trellis of candidate nonzero coefficient positions and
levels, including an all-zero alternative, and prices motion/prediction
proposals using its estimate of the evolving binary contexts. One state
survives per candidate position; this is an approximate rate-distortion
optimization, not a globally optimal search. From version 3, a multiscale
motion proposal and a small per-picture filter improve luma prediction.
The decoder adds a correction formed from clipped neighboring differences
using transmitted integer weights, before the picture becomes a reference.

Lossy encoding now writes version 5. It uses neighboring motion agreement
and residual activity to choose probability models for motion flags and
vector differences. A low-cost search shortlists three of eight additional
directional and planar predictors for joint rate-distortion scoring.
The trellis caches repeated magnitude costs by frequency band and activity;
this does not alter the bitstream syntax.

Run `python3 codec/test_legacy.py ./xcodec` to check decoded samples from
six fixed synthetic streams spanning versions 1–5. These tests do not
require any external media.

## GAL6: bounded-error predictive coding

```sh
./xcodec encode-near clip.yuv near.x 3840 2160 104 1
./xcodec decode near.x restored.yuv
```

The last parameter is an **absolute sample error bound** B (1 through 16),
not a target CRF or transform Q. A bound of 1 guarantees that every decoded
8-bit Y, U and V sample differs from its source by at most one level. Use
`encode ... 0` for exact lossless coding.

The encoder searches variable anchor intervals as in the exact profile.
Anchor pictures are coded reversibly, preserving high-quality references
for subsequent motion prediction. If the scheduler places anchors at
every frame the result can be exact even with a positive bound. Interior
pictures are coded from quarter-pixel motion and fitted filters. With
integer prediction p, the signed correction is rounded to the nearest
multiple of 2B, ties toward zero. The zero cell spans [-B, B] and the
maximum rounding error is B; clipping to [0, 255] cannot increase it.
Both sides use the same reconstructed spatial and temporal history,
including previously coded interior pictures. Thus the pointwise bound
does not accumulate across frames.

Version 6 stores B in the header's Q field. All filters, motion,
interval choices, range-coded residuals and framing count toward file
size. The decoder uses neither source footage nor a pre-trained model.
This is a distinct high-fidelity operating regime; compare decoded
metrics and file sizes rather than assuming a bound specifies a PSNR.

## GAL8: bounded-error coding with adaptive probability mixing

```sh
./xcodec encode-near-mix clip.yuv near-mix.x 3840 2160 104 1
./xcodec decode near-mix.x restored.yuv
```

This profile changes entropy coding, not the predicted or reconstructed
samples. For a fixed input, encoder build and error bound, its decoder
must reproduce the GAL6 reconstruction byte for byte. The integer
probability model uses different, online-trained weights for exact anchor
pictures and bounded-error interior pictures. Temporal agreement and
the size of a possible motion correction are evaluated on the quantized
residual grid; the original GAL7 contexts are unchanged at zero bound.
The two sets of weights are updated from decoded symbols only.
They add no side file, but mixing increases compute and is not guaranteed
to improve every stream.

## GAL9: transform-scale and prediction partition search

```sh
./xcodec encode-rd clip.yuv partitioned.x 3840 2160 104 24
./xcodec decode partitioned.x preview.yuv
```

The optional `encode-rd` accepts Q from 1 to 255, using the same
quantizer scale as the original transform mode. The default `encode`
still writes GAL5 for positive Q. GAL9 is a distinct lossy bitstream.

For each 16×16 region the encoder can copy a motion hypothesis derived
from previously coded neighbors, send explicit motion with no residual,
send four 8×8 residual transforms, code one 16×16 luma transform in four
frequency groups, or split luma prediction into 8×8 angular or locally
motion-compensated children. Chroma keeps its parent motion. The
candidate search also refines motion near the best translation.

Each competing partition starts from the same live arithmetic-coder and
probability state. The encoder compares actual reconstructed squared error
against a rate estimate from bytes emitted in the trial, pending carries,
and the change in log range. The chosen partition is replayed on the
real stream. Motion and coefficient candidates are still pruned; this
is not an exhaustive global rate–distortion optimum. This search trades
encoding time for coding efficiency. Compare full decoded outputs and
bytes at common quality rather than comparing Q numbers between codecs.

## GAL10: compact lossless prediction

```sh
./xcodec encode-compact clip.yuv compact.x 256 144 8 0
./xcodec decode compact.x restored.yuv
cmp clip.yuv restored.yuv
```

`encode-compact` accepts Q=0 only. Like the other exact profiles it
reconstructs every I420 sample, including anchor and intermediate frames.
`encode-best` also tries GAL10 and compares complete stream sizes.

A fixed bank of 64 prediction filters can be expensive for small pictures.
GAL10 chooses the bank separately for each plane: reuse its previous bank
in coding order, fit a single predictor, or partition by spatial activity,
temporal agreement, both, or both plus block phase. Each candidate starts
from a copy of the same live range coder and probability state. The encoder
counts bytes and pending carries for the mode, coefficient deltas and all
sample corrections before choosing a bank. This is a greedy plane decision,
not a global optimum. Only the selected mode and its deltas are sent.
Coefficients are quantized in steps of 4/512; corrections are unquantized.

GAL10 refines motion to eighth-pixel luma and sixteenth-pixel chroma using
six-tap integer interpolation. Signed causal residuals and gradients inform
the online probability model, including the first three magnitude prefix
decisions. The decoder needs no side file, learned weights or training pass.
The multiple trial encodes cost time, especially on large pictures; the
ordinary `encode` and `encode-mix` modes keep their original bitstreams.

`encode-best` tries two GAL10 motion searches on inter sequences. The
first minimizes absolute prediction error plus a motion penalty. The second
estimates coding cost from the bit lengths of residuals and their horizontal
and vertical differences, favoring smooth, predictable errors over noise.
The encoder compares the actual complete streams including headers and all
model data. Both searches use the same decoder; `encode-compact` still runs
only the first. A bigger search costs more time and cannot guarantee a win
on new footage.

## GAL11: adaptive 32×32 regions

```sh
./xcodec encode-super clip.yuv regions.x 3840 2160 104 24
./xcodec decode regions.x preview.yuv
```

This optional lossy profile takes Q from 1 to 255. The default encoder
and `encode-rd` retain their prior formats. At each complete 32×32
region the encoder compares splitting it into four 16×16 tiles against
using one shared predictor. A shared inter predictor may skip residuals
entirely. Otherwise the joint mode codes one 32×32 integer cosine
transform for luma and one 16×16 transform per chroma plane, grouping
their coefficients in 8×8 frequency bands. Partial edge regions split
implicitly. The joint and regular 16×16 inter predictions use separable
six-tap phase filters; fine 8×8 luma subpartitions retain GAL9 prediction.

Each trial starts from the same coded state. The selection criterion
uses reconstructed I420 squared error and a rate estimate from trial
bytes, pending carries and arithmetic range. Only the winning coded
bytes, contexts, motion fields and reconstructed samples survive. Neither
the decoder nor the encoder requires an external model. Motion proposals
are pruned, so the partition search is not a global optimum. Comparing
two profiles at the same Q is not a matched-quality comparison.

## GAL12: motion-aligned temporal display refinement

```sh
./xcodec encode-super clip.yuv base.x 3840 2160 104 24
./xcodec refine base.x refined.x clip.yuv
./xcodec decode refined.x playback.yuv
```

This optional second encoding pass takes a **GAL11** stream and the
same original I420 frames used to produce it. Use distinct input and
output paths. The caller is responsible for matching the source to the
base: there is no original-source hash in a GAL11 lossy bitstream.

GAL12 is self-contained. It carries the original coded pictures and
checksummed filter packets in **one file**. Compare the entire size of
`refined.x`, not the difference from the base. The base file, raw source
and any external weights are unnecessary at decode. Include both
encoding passes when reporting speed. This profile spends extra bits for
possible quality improvements. It does not guarantee a rate saving at
a particular quality.

The display window delays output by up to two pictures. For each picture,
integer multiscale searches align the two preceding and two following
unfiltered reconstructions at eighth-sample precision; a missing guide
at either end falls back to the current plane. On the encoder, ridge
regression fits additive luma corrections in six texture and alignment
classes. A sampled distortion-versus-rate check suppresses weak filters.
All active weights are quantized integers and transmitted. The decoder
recomputes alignment from the same decoded pictures and applies those
weights with integer arithmetic. Chroma, base predictions and the
reference frames used for motion compensation are not modified. This
costs extra decoding time and memory as well as the filter payload.

### Bit-identical SSE2 interpolation

The luma and chroma subpixel filters also use SSE2 on supported x86
builds, with the existing integer scalar fallback. This does not change
the stream or decoded samples. The following direct-oracle test covers
subpixel phases, edges and padded inputs for both implementations:

```sh
g++ -std=c++20 -O3 -ffp-contract=off codec/test_phase.cpp -o phase-check
./phase-check
g++ -std=c++20 -O3 -ffp-contract=off -DXCODEC_PORTABLE codec/test_phase.cpp -o phase-portable
./phase-portable
```

### Reversible transform-stream packing (GAL13 and GAL14)

```sh
./xcodec encode-super input.yuv base.x 1280 720 24 24
./xcodec repack base.x smaller.x           # GAL11 -> GAL13
./xcodec decode smaller.x output.yuv       # no input.yuv or base.x needed
./xcodec unpack smaller.x recovered.x
cmp base.x recovered.x

./xcodec refine base.x refined.x input.yuv
./xcodec repack refined.x packed.x         # GAL12 -> GAL14
./xcodec decode packed.x refined.yuv       # no intermediate unpack required
./xcodec unpack packed.x recovered.x
cmp refined.x recovered.x
```

Repacking is a reversible operation on a **lossy** encoded stream. It is not a
lossless representation of the source video. Keep the shorter file after
checking lengths: tiny streams can expand. `repack` accepts canonical GAL11
or GAL12 streams and `unpack` accepts their GAL13 or GAL14 counterparts.
The tools preserve the 16-byte header layout, changing only the version and
header CRC. Each coded picture uses the original syntax choices with a
different arithmetic probability model and a fresh length and CRC. The
interleaved GAL12 filter packets, including their framing, survive verbatim.
Transcoding verifies the input picture bytes by reproducing their arithmetic
coding in parallel; a failed command may leave a partial output, which must
be discarded. No file external to a packed stream is used by its decoder.

For an N×N transform (N = 8, 16, 32), the decoder takes the difference
between each available, already reconstructed top or left border and the
corresponding edge of the predicted tile, then projects those differences
onto the transform basis. Each revealed coefficient subtracts its contribution
from the two projected borders. The residual sign and strength of the unmet
edge constraints help estimate coefficient signs, magnitudes and significance
flags. This is a causal probability predictor, not a new residual transform or
a change to any pixel. Motion-neighbor agreement, predictor texture, local
coefficient occupancy and recent symbols are additional features. Both ends
start with a zeroed 8 MiB online log-odds table and identical ordinary syntax
priors. All updates are integer operations, with no external model or training
set. See [measurements and limitations](REPACK_RESULTS.md).

## Framing and validity

The 16-byte header contains `GAL`, a version byte, little-endian 16-bit
width and height, a 24-bit frame count, one Q byte and a 32-bit CRC.
Each coded picture carries a 32-bit range-payload length, a 32-bit CRC
and its coded payload. Dimensions, lengths, filter coefficients, motion,
residuals, termination bytes and checksums are all billed in the file
size. Model states carry across pictures. Picture order follows the anchor intervals
and recursive bisections; random access within a stream is not supported.
A decoder checks lengths, CRCs, major syntax limits and trailing bytes.
This is experimental research software, not a hardened decoder for
untrusted media. Discard output if decoding fails.

The lossless and lossy comparisons are distinct. A win at the identical
sample endpoint does **not** imply a win at lower bit rates, nor a finding
on other content. Do not compare lossless output size with a lossy source
or omit model/header costs from rate.


