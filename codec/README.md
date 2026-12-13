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
camera or clip. A four-frame anchor interval is recursively bisected. The
encoder estimates a global translation from a pyramid of reconstructed
references, then chooses per-tile spatially predicted motion. In version 2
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
samples. The format also accepts the original version 1 half-pixel streams.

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
optimization, not a globally optimal search.

Version 3 adds encoder-only multi-scale motion proposal search and in-loop
luma restoration whose parameters are carried in the bitstream. Older
streams remain decodable. This is a lossy research checkpoint, not a
verified equal-quality win over AV1 or HEVC.

## Framing and validity

The 16-byte header contains `GAL`, a version byte, little-endian 16-bit
width and height, a 24-bit frame count, one Q byte and a 32-bit CRC.
Each coded picture carries a 32-bit range-payload length, a 32-bit CRC
and its coded payload. Dimensions, lengths, filter coefficients, motion,
residuals, termination bytes and checksums are all billed in the file
size. Model states carry across pictures. Picture order is implicit in
the bisection schedule; random access within a stream is not supported.
A decoder checks lengths, CRCs, major syntax limits and trailing bytes.
This is experimental research software, not a hardened decoder for
untrusted media. Discard output if decoding fails.

The lossless and lossy comparisons are distinct. A win at the identical
sample endpoint does **not** imply a win at lower bit rates, nor a finding
on other content. Do not compare lossless output size with a lossy source
or omit model/header costs from rate.

