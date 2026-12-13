# L1: lapping the internal seams of a single-predictor tile

**Stopped.** Enabling the lapped alternative cost **0.258% more local
packet bytes** at matched luma PSNR on this development sample. It did
not clear either second-stage target. There is no new codec profile,
whole-video encode, generalization claim or change to the defaults.

The [protocol](protocol.json) fixed two decisions before measurements:

1. Do the affected residuals account for at least 15% of the actual
   packed file? **Yes: 20.358%.** This measures exposure, not waste.
2. At matched local luma PSNR, does adding a seam lift save at least
   20% of local bytes, and at least 3% of projected total bytes?
   **No:** the local rate increased. Multiplying +0.258% by the
   measured share gives +0.053% projected. That projection is an
   engineering screen, **not a measured whole-file rate or a bound**.

## What was eligible?

One instrumented decode of the existing [GAL14 Q24 strip](../../REPACK_RESULTS.md)
(3840×304, 33 frames, 311,810 bytes) retained the original I420 display
SHA-256. Eligible units were fully visible 16×16 luma tiles using one
predictor for all four quadrants. Empty groups were included. The
numerator counts only the arithmetic bins inside the four 8×8
residual calls or one 16×16 residual call, **after** the motion, mode
and partition decisions. It excludes chroma, skips, dependent child
predictors, joint 32×32 blocks, partial edges, framing, final flush,
restoration and display. The denominator includes the whole file.

| Existing transform | Tiles | Fractional equivalent bytes | Whole-file share |
|:--|--:|--:|--:|
| Mode 2: four 8×8 | 1,976 | 9,455.2 | 3.032% |
| Mode 3: one 16×16 | 10,792 | 54,022.3 | 17.325% |
| Both | 12,768 | 63,477.5 | 20.358% |

Prices are `8 × cursor advance + log2(range before / range after)`.
The sum of per-bin prices was cross-checked against the total over each
residual span, and the context IDs were checked against the expected
luma families. Most of this payload already uses a single 16×16 DCT,
not independent transforms on either side of a seam.

## What changed?

Within each 16×16 luma predictor's residual, a reversible integer lift
mixes four samples straddling its internal 8×8 boundary. It holds
two pairwise midpoints fixed and applies three rounded shears to
the differences, first along rows and then columns. Inverse lifting
runs in reverse order with opposite signs. There is no sample mixing
across tiles, pictures, or planes. The [exact rule](lap.h) uses Q4
samples, signed 64-bit intermediates and no intermediate clipping.
**Only the lifting step is reversible**, not the DCT and quantization.

The local decoder receives the same entire frozen predictor as the
local encoder. Its four inverse DCTs populate a private residual tile;
it undoes the lift before rounding, adding the predictor and clipping.
A causal integration would have to publish only this final tile and
predict P/B units from reconstructed coding references, not original
or display-corrected frames. The screen does not integrate that loop.

For each Q, the incumbent re-quantizes the original transform on the
same Q24 tile list. The alternative may keep it or select the lifted
8×8 group. An adaptive binary choice is coded on **every** eligible
tile, including those that do not switch. The decision uses clipped
sample SSE and the change in range-coded size including pending
carries. Ties keep the incumbent. Each arm resets the same GAL11 binary
model at each picture boundary. We count all 33 emitted packets per arm
per Q, including length, CRC and termination. All 198 local packets were
decoded again from the frozen predictor trace without access to the source
or original decisions and matched the encoder reconstructions byte for byte.

| Q | Incumbent B | Local PSNR dB | With option B | Local PSNR dB | Switched tiles | Selector bits, already included |
|--:|--:|--:|--:|--:|--:|--:|
| 20 | 86,892 | 38.62590 | 88,457 | 38.69440 | 1,904 | 6,409.2 |
| 24 | 71,358 | 38.04965 | 71,833 | 38.05593 | 1,520 | 4,466.4 |
| 28 | 60,463 | 37.46981 | 60,810 | 37.47117 | 2,004 | 5,971.7 |

The Q24 selector cost alone was equivalent to 558.3 bytes versus
475 more packet bytes overall. That attribution is not a free-selector
ablation: replacing flags can change the model trajectory. Quality uses
pooled squared error on the same 3,268,608 clipped luma samples before
any in-loop or display filtering. We integrate the piecewise-linear
difference in log packet bytes over **37.47117–38.62590 dB** only.

**Limitations.** Local packets share predictor, mode, geometry and
activity state from the unmodified Q24 decode. They are not standalone
video files. Resetting probability state each picture and using GAL11
rather than the full GAL14 repacker may favor either arm. This is why
Q24 incumbent bytes do not equal the corresponding fractional share
of the original file. Neither drift nor downstream metric effects are
measured. There are no new comparisons against production encoders.

## Checks without private inputs

From this directory, using Python 3 and C++20:

```sh
python3 -B check.py
build=$(mktemp -d)
g++ -std=c++20 -Wall -Wextra -Wpedantic -Werror -ffp-contract=off -O1 \
  -fsanitize=undefined -fno-sanitize-recover=all test_lap.cpp -o "$build/test"
"$build/test"
```

The standalone test checks 6,561 independent scalar cases, 65,536
extreme seam-intersection patterns, 10,000 random tile round trips
and eight out-of-range rejections. The checker reads [aggregate
eligibility](stats.txt) and [packet counters](packets.txt) to recompute
[the results](results.json). Counter columns, in order:

- Eligibility: display index, layer multiplier, mode, tile count, bin
  count, renormalization bytes, fractional range bits, summed bin bits.
- Local: display index, Q, option enabled, tile count, physical bytes,
  squared error, switches from modes 2 and 3, fractional selector bits,
  whole packet CRC32, reconstructed tile CRC32.

## Reproducing with the private strip

Use the unmodified `codec/xcodec.cpp` and `codec/global_motion.h`
at commit `a831568528d468ca7ddc7b3b06fdf4c38bfbe7a9`. The variables
`stream` and `raw` below refer to the exact encoded strip and the
original strip I420 identified in the protocol. Check their SHA-256
before running. Predictor traces and reconstructed pictures are private;
keep them outside the checkout.

```sh
umask 077
build=$(mktemp -d)
cp ../../xcodec.cpp "$build/gal14.cpp"
cp ../../global_motion.h "$build/"
patch -s -o "$build/meter.cpp" "$build/gal14.cpp" < meter.patch
g++ -std=c++20 -Wall -Wextra -Wpedantic -Werror -ffp-contract=off -O3 \
  -march=native -I"$build" "$build/meter.cpp" -o "$build/meter"
"$build/meter" decode "$stream" "$build/display.yuv" "$build/private.trace" > "$build/stats.txt"
sha256sum "$build/display.yuv" "$build/private.trace"
python3 -B check.py --stats "$build/stats.txt"
```

Only after matching the recorded display and trace hashes and the
first gate, use the same trace for the local comparison:

```sh
g++ -std=c++20 -Wall -Wextra -Wpedantic -Werror -ffp-contract=off -O3 \
  -march=native -I"$build" local.cpp -o "$build/local"
"$build/local" "$raw" "$build/private.trace" > "$build/packets.txt"
python3 -B check.py --stats "$build/stats.txt" --packets "$build/packets.txt"
```

[Run identity](run.json): GCC 14.2, Xeon Platinum 8573C, one worker,
CPU 3, nice 12, 768 MiB address-space cap. Meter: 8.696 s and 34,132 KiB
peak RSS. Local encode and replay together: 1.574 s and 8,800 KiB.
These timings are not ordinary codec throughput.
