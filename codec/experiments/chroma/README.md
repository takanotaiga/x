# CQA1: capped color-restoration experiment

Optional research wrapper, **not a new default profile**. At the frozen
GAL14 Q24 points below, CQA1 improved I420 PSNR and SSIM on all three
small test inputs. It costs 141–157 additional bytes. No luma sample
changed. VMAF was measured and remained unchanged, as expected for this
luma-only metric. The results do **not** establish a joint win over HEVC
or AV1, and are not measurements of a complete 4K sequence.

This version deliberately rejects decoded sequences exceeding **80,000,000
bytes** or with either dimension below 32. It fits a single set of parameters
per stream and holds several complete decoded planes and aligned guides in
memory. Its 80 MB input limit is not an 80 MB RAM bound. The frozen tests
were run with a 768 MiB virtual-address limit per codec/compiler process.
No native 104-frame run was attempted.

## Method

The complete GAL14 file is embedded without modification. Average each
decoded 2×2 luma patch to guide alignment at chroma resolution. For the two
preceding and two following pictures, use global and local motion search
and refine to eighth-pixel offsets. Interpolate Cb/Cr with the same selected
offsets. A missing guide uses the current plane. Neither the motion field
nor the guide frames are sent; both ends derive them from the base.

Four texture/alignment classes share a 38-component linear correction
across Cb and Cr. Features include clipped differences from the four
aligned guides, local curvature, transform boundaries, and correlations
with luma and the other chroma plane. On the encoder only, fit a ridge
model and a second fit weighted by inverse local variance. Compare the
first at gain 1 and the second at gains 0.85, 1 and 1.15. For each trial
apply the rounded integer weights, measure a sliding 8×8 chroma SSIM
proxy at stride four, and count the actual serialized weights. Select the
best positive improvement in the I420 SSIM proxy minus 0.025 times the
fractional byte cost, subject to non-increasing chroma squared error and
a 1% rate allowance. Otherwise emit a zero correction. The selection
proxy is not the final FFmpeg score. These were ordinary per-stream
encoder decisions and all fitted coefficients are in the bitstream.

The file is: four bytes `43 51 41 01`, little-endian GAL14 byte length and
CRC32 (4 bytes each), one range-coded weight packet with its length and
CRC32 (4 bytes each), then the original GAL14 bytes. File length includes
all of the above. CRC32 does not authenticate a file. Decoder inputs are
the capsule alone; no original, decoded sidecar or external weights.

## Frozen replay

Protocol: [cq1-frozen.json](cq1-frozen.json) (SHA-256
`2de5fc0bdae7615c01317fcabbde37b78d16df060dd762def44cf80163faff09`).
Each row of its `tests` array holds the tag, width, height, frame count,
fps, two local aliases, then hashes of the GAL14 file and its decoded
I420. [cq1-results.json](cq1-results.json) contains source, wrapper and
decoded digests, standalone timings and measured scores. Data are not
redistributed. The settings were fixed before evaluation. The two other
clips were not used to tune this correction but had appeared in earlier
codec experiments. This is not a blind generalization study.

| Frozen base | GAL14 → CQA1 bytes | Cost | PSNR average (dB) | SSIM All | VMAF both |
|:--|--:|--:|--:|--:|--:|
| Strip, 3840×304 ×33 | 311810 → 311967 | +0.050% | 40.591998 → 40.658255 | .973362 → .974535 | 95.152033 |
| FourPeople, 1280×720 ×24 | 69574 → 69715 | +0.203% | 40.817062 → 40.907758 | .967644 → .968799 | 92.327356 |
| BlueSky, 1920×1080 ×24 | 242435 → 242579 | +0.059% | 41.071777 → 41.248805 | .972539 → .973699 | 99.677057 |

FFmpeg 7.1.6 scored the independently decoded raw I420 outputs.
Netflix VMAF CLI 3.2.1 used `vmaf_v0.6.1`, not the full-frame 4K model.
Every luma plane also passed byte comparison. The strip is the first 33
frames cropped to rows [928, 1232) at native width, not a resize.
FourPeople and BlueSky use the first 24 frames. The predeclared screen
was at least +.001 absolute SSIM on two clips including a holdout, no
regressions on any of the three scores, and at most 1% extra bytes. It is
an internal screen, not a significance test.

Using the same x265 slow control ladders and independent log-byte
interpolation as [the base study](../../REPACK_RESULTS.md), the strip
deviations are −3.85% at matched PSNR but **+4.52% at matched SSIM**.
For FourPeople they are **+17.84%** and **+16.89%**, respectively.
Positive means this wrapper costs more. No HEVC ladder was measured
here for BlueSky. These are single points, not BD-rate or joint wins.

## Build and check

From this directory, with the original GAL14 source at commit
`a831568528d468ca7ddc7b3b06fdf4c38bfbe7a9`. The temporary include
name keeps the actual benchmark prototype unchanged. If the main codec
has moved on, use a checkout of that commit for the two copied files.

```sh
build=$(mktemp -d)
cp ../../xcodec.cpp "$build/gal14.cpp"
cp ../../global_motion.h "$build/"
flags="-std=c++20 -O3 -march=native -ffp-contract=off -Wall -Wextra -Wpedantic -Werror"
g++ $flags "$build/gal14.cpp" -o "$build/xcodec"
g++ $flags -I"$build" cq1.cpp -o "$build/cq1"
python3 -B test_cq1.py "$build/xcodec" "$build/cq1"
```

Use the Python front end (standard library) for input accounting and
new-output-only handling. The raw research binary is a batch worker
that assumes trusted, distinct input and scratch output paths. The
experiment is not a hardened format for arbitrary third-party files.

```sh
python3 -B study.py fit --xcodec "$build/xcodec" --cq1 "$build/cq1" base.x source.yuv result.cqa
python3 -B study.py decode --cq1 "$build/cq1" result.cqa shown.yuv
python3 -B study.py extract result.cqa recovered.x
cmp base.x recovered.x
```

The `fit` front end decodes the supplied base to temporary storage.
Reported fit timings measure only the subsequent coefficient fitting and
capsule creation, not that decode or production of the base. Standalone
decode timings do include decompression of the embedded base. To verify a
recorded input, provide its exact original I420 and matching GAL14 Q24 file
as identified in the JSON. This strict check needs the original VMAF binary
digest, FFmpeg on PATH and the benchmark directory (benchmark-only tools,
not linked into the codec). Small floating-point encoder differences on
other hosts can invalidate a strict bitstream reproduction.

```sh
python3 -B study.py verify --xcodec "$build/xcodec" --cq1 "$build/cq1" \
  --bench ../../../benchmarks/codec --vmaf /path/to/vmaf --tag FourPeople base.x source.yuv
```
