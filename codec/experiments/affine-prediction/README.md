# GAF1: local affine fields for forward anchors

**Negative result.** BlueSky benefited, but the development strip
did not. The frozen rule required at least 3% lower rate at matched
PSNR **and** SSIM on both clips, with no VMAF rate regression above 1%.
Neither clip met that bar. The ordinary codec and its defaults were
not changed. No fresh full-length 4K sequence was encoded.

The [protocol](protocol.json) was fixed before coding. The development
input was a 3840×304 native crop (luma rows [928,1232), first 33 pictures,
30 fps). Validation used BlueSky 1920×1080, first 24 pictures at 25 fps.
Both were previously seen, not blind samples. All three quantizers were
retained. Scores use the raw unpadded 8-bit I420 displays.

## Matched-rate results

Each estimate compares complete GAF14 and original GAL14 on the
intersection of their measured quality spans, separately by metric.
Integrate piecewise-linear log bytes between measured knots and
exponentiate the difference in interval means. Negative is smaller.
These sparse curves do not establish joint quality parity.

| Input | PSNR | SSIM | VMAF |
|:--|--:|--:|--:|
| Strip | +0.09% | +0.11% | −0.26% |
| BlueSky | −1.64% | −1.84% | −1.52% |

Using the prior [x265 slow ladder](../../REPACK_RESULTS.md) on the
strip only, restricting all three curves to common support, GAF14
cost **2.40% less at matched PSNR but 10.06% more at SSIM**. GAL14 cost
2.49% less and 9.94% more respectively. No extrapolation, no external
BlueSky, VMAF or AV1 control for this experiment. [Exact intervals](rates.json).

## Individual observations

GAL14 → GAF14. Entire file sizes include every packet. FFmpeg 7.1.6
PSNR average (dB), SSIM All, and Netflix VMAF `vmaf_v0.6.1`.

| Clip | Q | Total bytes | PSNR | SSIM | VMAF |
|:--|--:|--:|--:|--:|--:|
| strip | 20 | 381524 → 381215 | 41.554083 → 41.554308 | 0.978186 → 0.978186 | 97.395608 → 97.403329 |
| strip | 24 | 311810 → 311886 | 40.591998 → 40.582989 | 0.973362 → 0.973305 | 95.152033 → 95.213319 |
| strip | 28 | 262433 → 262469 | 39.758212 → 39.758212 | 0.968485 → 0.968485 | 92.628124 → 92.628124 |
| BlueSky | 20 | 294089 → 288647 | 41.850391 → 41.832604 | 0.975370 → 0.975326 | 99.720038 → 99.722205 |
| BlueSky | 24 | 242435 → 237475 | 41.071777 → 41.063374 | 0.972539 → 0.972523 | 99.677057 → 99.669946 |
| BlueSky | 28 | 203109 → 198724 | 40.378652 → 40.350577 | 0.969589 → 0.969546 | 99.340392 → 99.327846 |

Byte differences relative to the original, by role. Initial intra
picture and main header lengths are unchanged. Anchor indices are
zero-based in display order. P excludes the field packets in this table.
B counts include every intermediate picture.

| Clip | Q | Grid-enabled P | Δ P | Field packets | Δ B | Δ filters | Δ total |
|:--|--:|:--|--:|--:|--:|--:|--:|
| Strip | 20 | 8, 16 | −366 | +420 | −364 | +1 | −309 |
| Strip | 24 | 8 | −300 | +228 | +48 | +100 | +76 |
| Strip | 28 | none | 0 | +36 | 0 | 0 | +36 |
| BlueSky | 20 | 8, 16 | −5898 | +459 | −53 | +50 | −5442 |
| BlueSky | 24 | 8, 16, 23 | −6199 | +675 | +549 | +15 | −4960 |
| BlueSky | 28 | 8, 16, 23 | −5820 | +675 | +659 | +101 | −4385 |

On the strip at Q24, saving 300 picture bytes did not pay for the
228 field bytes **and** 148 additional later-picture and filter bytes.
At Q28 every field was OFF: the original display was byte-identical,
but the four explicit flags and their framing still cost 36 bytes.
Per-picture lengths, P decisions, in-loop errors, displayed P scores,
digests and timing details are in [observations.json](observations.json).
The recorded OFF and ON trials share a causal prefix and therefore
need not equal the corresponding original GAL14 picture.

Single-worker Linux runs on CPU 3, nice 12, Xeon Platinum 8573C,
GCC 14.2, 768 MiB virtual-memory cap per codec. Production sums the
native encoder, refinement and repack. The standalone timing uses the
separate scalar reference build, deliberately not a speed comparison.

| Clip | Q | Encoder s | Production s | Scalar standalone s |
|:--|--:|--:|--:|--:|
| Strip | 20 | 29.219 | 39.360 | 42.563 |
| Strip | 24 | 25.169 | 35.017 | 41.476 |
| Strip | 28 | 25.365 | 38.404 | 49.105 |
| BlueSky | 20 | 42.893 | 56.022 | 58.501 |
| BlueSky | 24 | 34.829 | 49.710 | 58.764 |
| BlueSky | 28 | 31.108 | 43.648 | 56.957 |

## Geometry and causal coding

GAF1 is an experimental family, **not a GAL14-compatible bitstream**.
It keeps the unmodified encoder’s translation, quantization, GOP and
filter algorithms as the first option. For each P picture it tests one
additional reference. This is the previous reconstructed anchor warped
by a piecewise affine mesh. Both options start from the same coding
history, including earlier B packets. Fields are never derived from
source frames at decode time. This experiment does not include the
A1 partition repricing, CQA1 color correction or near-lossless coding.

To build a candidate, estimate translations on 16×16 patches near
the centers of 32×32 cells. Use pyramid seeds followed by half-sample
search and then quarter- and eighth-sample refinement with six-tap
sampling. At each grid node, fit local affine regressions over the
nearby correspondences with four robust reweighting steps. Only the
node offsets are transmitted, not the search inputs or regressions.

At decode time the mesh uses a 256-luma-pixel spacing. Each cell has
a fixed top-left to bottom-right diagonal. Integer barycentric weights
interpolate backward offsets in eighths of a luma sample; ties round
away from zero. A chroma center is half a luma sample right and down
from the upper-left sample of its 2×2 neighborhood. Six-tap phases
use the original integer 1/128 table, with clamped edge extension and
one final rounding. The original reference bypasses resampling when
the field is off or all zero. Other fields followed by nonzero residual
translations can filter the reference twice. See the
[protocol](protocol.json) for exact coordinates and integer ranges.

Each P trial goes through a canonical entropy reparse, not an estimate
from motion-vector bits. Let E be the sum of squared errors over all
visible I420 samples of that reconstructed picture, before the delayed
display filter. Let R be the exact length of its packed **picture and
field packets together**, including both sets of framing. The encoder
picks the lower value of

```text
6400 × E + 21 × (11 × Q)² × R
```

and chooses translation when tied. It checks the reconstruction against
the separate canonical reparse, then uses that reparse as the reference.
The trial score is local: B pictures, future prediction and delayed
display filtering can change later. They are included in the final
standalone file and measurements, not in this P cost formula.

## Format and validation

The 16-byte header uses the three ASCII bytes `GAF`, then a numeric
stage byte (11, 12 or 14). Other header fields and CRC32 follow GAL.
There is no stage 13. Inputs must have even dimensions 32…4096, at
most 3,000,000 pixels per picture, 1…64 pictures, Q 1…255, and no
more than 80,000,000 uncompressed I420 bytes. These input limits are
not a memory-use guarantee.

Each P picture, and **only** a P picture, is preceded by an 8-byte
length/CRC32 header and a flag byte. OFF is exactly 9 bytes. ON adds
a pair of little-endian signed int16 offsets in [−16384, 16384] per
grid node in row-major order. ON costs 201 bytes for the strip and 225
for BlueSky. The decoder rejects invalid lengths, flags and offsets,
bad CRCs, truncated packets and trailing bytes. CRC is not authentication.
The code is intended only for known research inputs.

Every stage-14 stream was unpacked to **byte-identical stage 12**. An
independently built non-vectorized decoder read each complete stage-14
file, with no source path, and reproduced the same raw display as the
native stage-12 decoder. Existing GAL streams remain separate. Generated
fixtures exercise existing GAL11/14, repeated encodes, short and long
GOPs, partial tiles, flat and edge patterns, signed fields, all-zero
fields, explicit OFF, limits, damaged inputs, aliases and malformed
fields. The checker verifies every recorded decision against the actual
packet charges, not just a claimed output size.

## Reproduction

From this directory use the original `codec/xcodec.cpp` and
`codec/global_motion.h` from commit
`a831568528d468ca7ddc7b3b06fdf4c38bfbe7a9`. No media are needed for
these checks. The patch is applied to a temporary copy only.

```sh
python3 -B check_gaf.py
python3 -B check_gaf.py --print
build=$(mktemp -d)
cp ../../xcodec.cpp "$build/gal14.cpp"
cp ../../global_motion.h "$build/"
patch -s -o "$build/gaf.cpp" "$build/gal14.cpp" < gaf.patch
sha256sum "$build/gaf.cpp"  # 3f1b4641d22b9c4a3017e38e83e5e1fbdfb0c35365bbbdd5c76d4ebe89660a3d
flags="-std=c++20 -ffp-contract=off -Wall -Wextra -Wpedantic -Werror"
g++ $flags -O3 -march=native "$build/gal14.cpp" -o "$build/gal14"
g++ $flags -O3 -march=native "$build/gaf.cpp" -o "$build/gaf"
g++ $flags -O1 -fno-tree-vectorize -DXCODEC_PORTABLE "$build/gaf.cpp" -o "$build/scalar"
g++ $flags -O0 -I"$build" test_geometry.cpp -o "$build/geometry"
"$build/geometry"
python3 -B test_affine.py "$build/gal14" "$build/gaf" "$build/scalar"
```

The numerical checker loads only JSON and the patch, including the
original records in [the Q sensitivity study](../chroma-sensitivity/)
and [Q24 lab](../chroma/). It cannot attest to pixels without the
original media. To reproduce an observation use the exact unpadded
I420 input and frame rate (as a rational), dimensions, frame count
and Q. Keep all paths distinct.

```sh
d=$(mktemp -d)
"$build/gaf" encode-affine "$raw" "$d/11.x" "$w" "$h" "$n" "$q" 2>"$d/choices"
"$build/gaf" refine "$d/11.x" "$d/12.x" "$raw"
"$build/gaf" repack "$d/12.x" "$d/14.x"
"$build/gaf" unpack "$d/14.x" "$d/back.x"
cmp "$d/12.x" "$d/back.x"
"$build/gaf" decode "$d/12.x" "$d/refined.yuv"
"$build/scalar" decode "$d/14.x" "$d/display.yuv"
cmp "$d/refined.yuv" "$d/display.yuv"
python3 -B inspect_gaf.py "$d/14.x" "$d/choices"
wc -c "$d/14.x"
PYTHONPATH=../../../benchmarks/codec python3 -B - "$w" "$h" "$n" "$fps" \
  "$raw" "$d/display.yuv" "$vmaf" <<'PY'
from pathlib import Path
import sys
from rd import quality
_, w, h, n, fps, raw, decoded, vmaf = sys.argv
meta = dict(width=int(w), height=int(h), frames=int(n), fps=fps)
print(quality(meta, Path(raw), Path(decoded), Path(vmaf), "vmaf_v0.6.1", single_thread=True))
PY
```

Per-anchor display PSNR and SSIM use the same FFmpeg measurement with
the corresponding one-frame reference and decoded slices. Per-anchor
VMAF uses each frame’s value in the complete sequence report, not a
singleton run with reset temporal state.

