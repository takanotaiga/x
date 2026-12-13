# Streaming CQA1: separate experimental wrapper

This is an opt-in research program, not a change to the default codec or
to the [80 MB CQA1 laboratory](../chroma/README.md). It places a small
color correction in front of a complete, unchanged GAL14 stream. **It is
not a source-lossless profile.** The old lab and this implementation use
the same syntax, features and model selection. The old lab still rejects
a full native clip. This implementation keeps that default admission
limit and adds an explicit `--large` mode.

## One fixed native test

3840×2160, 104 frames, 30 fps, 8-bit planar 4:2:0. The base is the
previously measured Q24 GAL14 stream. No fresh underlying encode.
[Protocol](native-cqa-freeze.json) and [numerical record](native-cqa.json).
All counts are complete file lengths, not sums of coefficient payloads.

| Stream | Bytes | PSNR average (dB) | SSIM All | VMAF 4K |
|:--|--:|--:|--:|--:|
| GAL14 Q24 | 9,047,925 | 39.837878 | 0.972343 | 99.279896 |
| CQA1 over GAL14 | 9,048,064 | 39.939096 | 0.974389 | 99.279896 |
| HEVC CRF28 | 9,536,936 | 39.900797 | 0.975442 | 99.302645 |
| HEVC CRF30 | 7,524,101 | 38.702755 | 0.969040 | 98.489425 |
| AV1 CRF34 | 11,980,988 | 41.399491 | 0.980993 | 99.764009 |
| AV1 CRF44 | 6,419,854 | 38.481150 | 0.967235 | 97.677199 |

The complete capsule adds 12 header bytes and 127 framed weight bytes
to GAL14: **+139 bytes (0.0015%)**. Relative to its own base,
PSNR changed by +0.101218 dB and SSIM by +0.002046.

The extraction check recovered the complete GAL14 stream byte-for-byte.
Standalone decode reconstructed 1,293,926,400 bytes of enhanced I420 using
only the CQA1 capsule. A separate
comparison checked every luma frame against the archived GAL14 display.
Aggregate PSNR and SSIM include chroma. The metric model here is
`vmaf_4k_v0.6.1` on all frames; the pilot tests use a different VMAF model.
The measured change in color fidelity should not be described as improved
luma quality. On the final 104 frames, FFmpeg measured Cb/Cr PSNR of
45.634552/47.878208 dB and Cb/Cr SSIM of .981588/.988401. Luma stayed at
38.501270 dB and .969087. The full raw SHA-256, unchanged luma digest,
compressed digest and recovered-base digest are in the numerical record.

## Comparison scope

Frozen primary controls: single-thread x265 slow CRF 28 and 30, and
single-thread libaom AV1 CPU 3 with 16-frame lag at CRF 34 and 44.
The source and scoring model match the measured candidate. For each
quality target independently, interpolate log bytes between the two
bracketing measurements. Report `100 × (candidate_bytes / estimate − 1)`.
Negative means fewer bytes, positive means more. Outside the measured
range, report *unbracketed* rather than extrapolating. The columns
therefore compare different operating points, not a simultaneous match.
This is not BD-rate, a subjective test, or a claim of general superiority.

| Relative to control | PSNR | SSIM | VMAF 4K |
|:--|--:|--:|--:|
| HEVC 28/30 | *unbracketed* | -1.35% | -4.49% |
| AV1 34/44 | +3.20% | +1.89% | -12.72% |

Neither side simultaneously dominates the other on file length and all
three scores at any of these frozen measured control points.

**Sensitivity check only.** Adding the independently measured x265 slow
CRF29 point (8,479,472 bytes, 39.300843 dB, SSIM 0.972407, VMAF 98.961131)
changes the local brackets as follows. This does not replace the fixed
primary HEVC pair above.

| Relative to control | PSNR | SSIM | VMAF 4K |
|:--|--:|--:|--:|
| HEVC 28/29/30 | *unbracketed* | -1.18% | -4.38% |

At the actual measured HEVC CRF28, CQA1 uses fewer bytes and has higher
PSNR, but lower SSIM and VMAF. At matched AV1 PSNR and SSIM this point
still costs more; the VMAF-only rate estimate goes the other way. This
is not a simultaneous matched-quality win.

## Memory and verification

- Fit reads the pinned base reconstruction and original I420 **twice**,
  first accumulating sufficient statistics and then testing the four
  fixed trials against the baseline. No external coefficient file is
  used. The complete weights, lengths and CRCs are transmitted.
- Standalone decode feeds the unchanged GAL14 decoder into a one-picture
  stream buffer. A five-entry window retains the two previous and two
  following guides around each picture. Only the center needs aligned
  color planes. End positions use the same current-picture fallback as
  the frozen lab. The compressed payload is checksummed and copied with a
  fixed 64 KiB buffer. This is bounded-memory processing, **not** a live
  one-pass encoder.
- Default input cap: 80,000,000 decoded bytes. The separate `--large`
  guard permits up to 1.25 GiB decoded I420, at most 8,300,000 luma
  samples per frame. The input compressed file is separately capped at
  100,000,000 bytes. Use distinct, new outputs and trusted test inputs.
- [Pilot equivalence](windowed.json): before the native test, the three
  frozen small clips were re-fit, decoded and extracted using this exact
  executable. Every capsule, decoded output and extracted base matched
  the previous implementation byte-for-byte. The synthetic checks cover
  short windows, multiple GOPs, truncation, checksum failures, aliasing,
  and geometry limits with repaired CRCs.
- One process at a time on a shared Xeon Platinum 8573C, logical CPU 3,
  nice 12, 768 MiB hard virtual-address limit, more than 6 GiB available
  before each launch. Wall times exclude guard waits and independent
  file checks. Fit reuses an existing decoded base, so it is not the
  total video encoding time.

| Stage | Wall s | Peak RSS KiB |
|:--|--:|--:|
| Additional fit + packet creation | 264.269 | 67,276 |
| Optional base extraction | 0.139 | 27,680 |
| Standalone decode (including GAL14) | 298.444 | 274,512 |

The earlier GAL14 base had a cumulative production time of 1,262.943 s
and a standalone decode of 446.896 s. The sum of those earlier stages
and this additional fit is 1,974.108 s; this is not a newly timed
end-to-end run. Extraction is only an integrity check, not needed for
playback. No real-time throughput claim.

## Reproduction

From this directory, with GCC 14.2.0 and the GAL14 source at commit
`a831568528d468ca7ddc7b3b06fdf4c38bfbe7a9`. The include alias keeps
that exact source separate from the optional wrapper. The private
benchmark is not required for either check below.

```sh
build=$(mktemp -d)
cp ../../xcodec.cpp "$build/gal14.cpp"
cp ../../global_motion.h "$build/"
flags="-std=c++20 -O3 -march=native -ffp-contract=off -Wall -Wextra -Wpedantic -Werror"
g++ $flags "$build/gal14.cpp" -o "$build/xcodec"
g++ $flags -I"$build" ../chroma/cq1.cpp -o "$build/cq1"
g++ $flags -I"$build" cq-window.cpp -o "$build/cq-window"
python3 -B test_stream.py "$build/xcodec" "$build/cq1" "$build/cq-window"
python3 -B test_stream.py --numeric
```

The first check generates tiny inputs and exercises all three executables.
The second verifies the recorded hashes, totals, clip matches, and metric
interpolation; it is not itself a re-encode. To repeat a full experiment,
use the exact GAL14 file and original raw I420 identified in the protocol,
plus its matching decoded base. If those files are not available, the
same commands also work with your own valid inputs within the stated caps.

```sh
"$build/xcodec" decode base.x before.yuv
"$build/cq-window" --large fit base.x before.yuv original.yuv result.cqa
"$build/cq-window" --large extract result.cqa recovered.x
cmp base.x recovered.x
"$build/cq-window" --large decode result.cqa shown.yuv
wc -c result.cqa shown.yuv
sha256sum base.x before.yuv original.yuv result.cqa shown.yuv
```

For the original native dimensions only, the benchmark helper uses
FFmpeg and the Netflix VMAF CLI for measurement, not inside either codec:

```sh
PYTHONPATH=../../../benchmarks/codec python3 -B - /path/to/vmaf <<'PY'
import sys
from pathlib import Path
from rd import quality
meta = dict(width=3840, height=2160, frames=104, fps="30/1")
print(quality(meta, Path("original.yuv"), Path("shown.yuv"),
              Path(sys.argv[1]), "vmaf_4k_v0.6.1", single_thread=True))
PY
```
