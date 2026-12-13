# T1: three pictures in one motion-compensated volume

**Stopped at the synthetic gate.** On the translating texture, T1 reduced
bytes at equal PSNR by 1.11% and at equal SSIM by 0.88% versus the
unchanged GAL14 encoder. On the crossing foreground it chose the ordinary
subtree in every window and was about 2% worse than unmodified GAL14.
Neither result approached the [predeclared thresholds](protocol.json).

No natural images, footage, external reference encoders or post-hoc
quality settings were used. This is a bounded test of an optional
architecture, not a change to the codec defaults or a comparison against
AV1 or VVC.

## Why it stopped

All rates use **complete individual nine-frame files**. Negative means
smaller. PSNR and SSIM are matched separately; no extrapolation is used.

| Generated scene | Control | Matched PSNR | Matched SSIM | Required saving in both |
|:--|:--|--:|--:|--:|
| A: translation | Original GAL14 | −1.114% | −0.882% | 10% |
| A: translation | Reset control | −1.722% | −1.494% | 10% |
| B: crossing, reversal | Original GAL14 | +2.137% | +2.022% | 5% |
| B: crossing, reversal | Reset control | 0% | 0% | 5% |

At Q24 on A, the two ordinary reset windows cost **212 bytes**; the two
volume packets together cost **111**. But **6,180 of 6,493 bytes** of
the original stream were already in the three immutable anchor packets.
The candidate is 28 bytes of header, 6,180 bytes of anchors, 111 bytes
of window data and 117 bytes of display data: **6,436 bytes**. The large
local improvement hardly affected this short, anchor-heavy file. This is
a fixed-Q observation on this fixture, not a general bound on long GOPs.

On B at Q24, forcing both volume windows raises their payload from
2,017 to 5,752 bytes and display packets from 117 to 699 bytes. With
the same 8,743 bytes of anchors, the forced stream is 15,222 bytes,
34.766 dB, SSIM 0.914595. Falling back costs 10,905 bytes, 34.984 dB,
SSIM 0.918883. The joint displacement and small blend alphabet could
not handle this case economically. T1 and the reset control coincide
on B; neither removes the cost of restarting probability models
compared to the untouched 10,748-byte original.

| Clip | Q | Original bytes | Reset bytes | Selected bytes | Mask | Selected PSNR dB | Selected SSIM |
|:--|--:|--:|--:|--:|--:|--:|--:|
| A | 20 | 8,284 | 8,318 | 8,211 | 3 | 35.79067 | 0.929089 |
| A | 24 | 6,493 | 6,537 | 6,436 | 3 | 35.14910 | 0.917637 |
| A | 28 | 5,414 | 5,456 | 5,353 | 3 | 34.67541 | 0.907607 |
| B | 20 | 13,426 | 13,629 | 13,629 | 0 | 35.68744 | 0.931204 |
| B | 24 | 10,748 | 10,905 | 10,905 | 0 | 34.98422 | 0.918883 |
| B | 28 | 9,111 | 9,243 | 9,243 | 0 | 34.47373 | 0.908650 |

[All four alternatives at each point](observations.json) include
framing, packet sizes, display and coded-reconstruction hashes, SSE,
PSNR, SSIM, and the unmodified control. [Matched rates](results.json)
integrate the difference in piecewise-linear natural-log sizes over the
common metric interval, then exponentiate and subtract one. Strict
monotonicity, at least 0.5 dB and 0.002 SSIM overlap, and both required
savings against both controls per clip were mandatory. Pooled PSNR uses
all I420 samples; SSIM is FFmpeg's nine-frame All value.

## What the standalone experiment codes

The [C++20 lab](t1.cpp) accepts one fixed geometry/length and the three
quantizers only. It first takes the original coded anchor packets in
order 0, 8, 4. It copies them **in full**, including their arithmetic
termination, lengths and CRCs, into every candidate. It reconstructs
these three pictures without display correction. There is no reference
to a separate video at decode. Reordering is fixed by the profile;
nothing beyond frame 8 is needed. It buffers the complete nine-picture
test rather than implementing general streaming.

Each of [0,4] and [4,8] codes its three interior pictures independently
of the other window. One header bit per window selects either:

- **Reset control:** unchanged GAL11 closed-loop search and GAL14
  repacking for that three-picture dyadic subtree. Both probability
  states restart at each window.
- **Volume:** a single packet, with 64×64 space-time columns split at
  most once to 32×32. Each leaf signals a differential four-frame
  displacement, one of three endpoint blends, a whole-leaf skip,
  and residuals if needed. Both endpoints are decoded first. A shared
  displacement maps output coordinates to both anchors. Blending uses
  temporal distance, left only, or right only. No true motion, object
  mask, source samples, or future display-corrected pixels are available
  to the decoder.

All columns use fixed output positions, avoiding holes from forward
scattering. Let `r[t]` be the residual relative to the two reconstructed
endpoints, `W(s,t)` a bilinear gather from position t into source s, and
`R` nearest-integer rounding with ties away from zero. Interior residual
gathers clamp to the column rather than leaking into the next one.

```
H1 = r1 - R(W(2,1) r2 / 2)
H3 = r3 - R(W(2,3) r2 / 2)
L2 = r2 + R((W(1,2) H1 + W(3,2) H3) / 3)
```

The spatial DCT, quantization and entropy coding operate on L2, H1
and H3, in that order. During inversion, restore the middle residual
from decoded L2 and decoded H1 and H3, then use that same restored
middle residual to invert both detail equations. No inverse warp is
needed. Clip only after adding the final predictor. Only the lifting
step is exact; transform rounding and quantization are lossy. No
restored interior picture becomes an anchor in this fixed design.
The original post-display stage still fits and transmits all nine
filter packets, charged again for each complete alternative.

Masks 0–3 identify the two independent window choices; bit zero is the
first window. The 28-byte T1V1 header includes geometry, I420 format,
frame count, Q, mask, 30/1 frame rate, first tick 0 and CRC32. Every
packet includes a length, CRC and final range flush. Constant cadence
and fixed packet order specify the timestamps without a side index.
Original GAL14 is counted with its own 16-byte header and external
playback rate, not padded to match T1. The candidate minimizes pooled
post-display SSE plus `0.105 × (20Q)² / 256` per actual file bit over
the four alternatives; ties prefer the lower mask. It never selects
different masks for different evaluation metrics.

## Reproduce

The aggregate audit needs only Python 3:

```sh
python3 -B check.py
```

For a complete run, use `codec/xcodec.cpp` and `codec/global_motion.h`
at commit `a831568528d468ca7ddc7b3b06fdf4c38bfbe7a9`. Run from this
directory. Only [procedural stimuli](stimulus.cpp) are generated:
320×192, 8-bit I420, nine frames each. No media download is required.
The first script verifies standalone output on every mask before the
second script measures the frozen candidates. FFmpeg is a scorer only,
not a dependency of the encoder or decoder.

```sh
build=$(mktemp -d)
cp ../../xcodec.cpp "$build/gal14.cpp"
cp ../../global_motion.h "$build/"
for name in gal14 stimulus t1; do
  src="$name.cpp"
  if [ "$name" = gal14 ]; then src="$build/gal14.cpp"; fi
  g++ -std=c++20 -O3 -march=native -ffp-contract=off \
    -Wall -Wextra -Wpedantic -Werror -I"$build" "$src" -o "$build/$name"
done
python3 -B verify.py "$build/gal14" "$build/t1" "$build/stimulus" "$build/run"
python3 -B measure.py "$build/run" > "$build/observations.json"
python3 -B check.py "$build/observations.json"
```

To decode any one emitted file using only that file and the decoder:

```sh
"$build/t1" decode "$build/run/A24/trial/3.t1" "$build/display.yuv" "$build/coding.yuv"
```

[Verification](verify.py) compares identical anchor packets and
pre-display anchor samples against the original coding reconstruction.
The encoder's reference inverse independently clamps each interpolation
tap and rounds signs by magnitude; the decoder clamps the sampling
coordinate and uses signed integer rounding. Signed extremes, fractional
and boundary displacements, and the three blend classes are checked
before coding. A fresh process, without a source file in its working
directory, decodes each alternative and must match both the entire
coding reconstruction and final display. A20 masks 0 and 3 additionally
require rejection of truncated, corrupt, out-of-range mask, and
trailing-byte streams.

The [build record](run.json) documents the tested binaries and source
hashes. The conclusion applies only to these two synthetic inputs and
this bounded search. No speed comparison or natural-video test follows
from the result.
