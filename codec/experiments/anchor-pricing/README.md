# Pricing anchor decisions using their eventual GAL14 cost

**Not promoted.** Replacing the original encoder’s partition cost
with the cost of the final entropy pass did not reach the predeclared
3% matched-rate improvement. The ordinary codec and decoder are unchanged.
This is a patch for an optional research encoder, not a format revision.

[Protocol](protocol.json) SHA-256:
`3725352dc7d792e01e2d037f3bccf49bd1844e93aa2a1723dc168c69ecbbb96a`.
Both inputs and all three quantizers were fixed before any real-clip
measurements. The development strip is 3840×304, the first 33 pictures
cropped to rows [928, 1232) at 30 fps. The separate validation clip is
FourPeople, 1280×720, first 24 pictures at 60 fps. Both appeared in
earlier experiments. This is not a blind validation study. No new
full-length 4K encode or extrapolation from the crop.

## Complete files at matched measured quality

The original is the unmodified GAL14 data recorded **before** color
correction in the [Q sensitivity study](../chroma-sensitivity/).
Independent PSNR, SSIM and VMAF comparisons use the overlap of the
two measured quality spans. For each curve integrate piecewise-linear
log file size on that interval. Exponentiate the difference of means
and report the relative byte change, with negative meaning smaller.
These are sparse-curve estimates, not joint quality matches.

| Input | Priced vs original at PSNR | At SSIM | At VMAF |
|:--|--:|--:|--:|
| Strip | −0.44% | −0.46% | −0.62% |
| FourPeople | −0.70% | −1.21% | −1.60% |

For comparison to [x265 slow CRF26/28/30](../../REPACK_RESULTS.md),
intersect all **three** ranges at each score, which changes the interval
on some rows. No VMAF control for these clips was available in that ladder.
See [rates.json](rates.json) for every exact support.

| Input | Metric | Shared interval | Original vs x265 | Priced vs x265 |
|:--|:--|:--|--:|--:|
| Strip | PSNR | 39.775888–41.554083 | −2.51% | −2.93% |
| Strip | SSIM | .969672–.978186 | +9.94% | +9.44% |
| FourPeople | PSNR | 40.187041–41.142947 | +20.20% | +19.41% |
| FourPeople | SSIM | .964755–.969668 | +24.14% | +22.67% |

The modest gains do not establish an external win. At the same Q,
the **actual file grew on five of six rows**, and FourPeople Q20 lost
some VMAF. The strip SSIM gap and both FourPeople gaps remain large.

## Direct observations

Original → repriced, total GAL14 bytes with all headers, packet framing
and filter weights. Scores use FFmpeg PSNR average in dB and SSIM All
on 8-bit I420, and Netflix VMAF `vmaf_v0.6.1`.

| Input | Q | Bytes | PSNR | SSIM | VMAF |
|:--|--:|--:|--:|--:|--:|
| strip | 20 | 381524 → 381768 | 41.554083 → 41.586815 | 0.978186 → 0.978353 | 97.395608 → 97.460513 |
| strip | 24 | 311810 → 311986 | 40.591998 → 40.609174 | 0.973362 → 0.973462 | 95.152033 → 95.276846 |
| strip | 28 | 262433 → 262014 | 39.758212 → 39.775888 | 0.968485 → 0.968595 | 92.628124 → 92.628363 |
| FourPeople | 20 | 82925 → 83212 | 41.580522 → 41.632526 | 0.971039 → 0.971353 | 93.705416 → 93.660183 |
| FourPeople | 24 | 69574 → 69777 | 40.817062 → 40.860059 | 0.967644 → 0.967979 | 92.327356 → 92.554183 |
| FourPeople | 28 | 60145 → 60440 | 40.134596 → 40.187041 | 0.964447 → 0.964755 | 90.964165 → 91.225273 |

[Raw measurements and hashes](observations.json) include all six new
points. Single-worker, CPU 3, nice 12, Xeon Platinum 8573C, GCC 14.2,
768 MiB virtual-memory cap per process. Production sums the new encoder,
reference refinement and reference repack. Verification and independent
metrics are excluded. Timings are single shared-host observations, not
claims about real-time speed.

| Input | Q | Encoder alone s | Production s | Standalone decode s |
|:--|--:|--:|--:|--:|
| Strip | 20 | 35.377 | 44.662 | 8.366 |
| Strip | 24 | 29.308 | 38.325 | 8.075 |
| Strip | 28 | 26.356 | 36.183 | 8.474 |
| FourPeople | 20 | 18.262 | 24.419 | 5.027 |
| FourPeople | 24 | 12.426 | 17.871 | 4.026 |
| FourPeople | 28 | 10.999 | 15.667 | 4.152 |

## What changed

This is a **separate encoder experiment**, not a new bitstream. It uses
the fixed [protocol](protocol.json) and existing ordinary lossy modes,
not bounded-error GAB8 or the color wrapper. Only `encode-priced`
opts in. Its output is standard GAL11. The unmodified reference application
performs GAL12 refinement, GAL14 packing, unpacking and all final decodes.
Both the GAL12 file recovered by the decoder and the raw I420 displays
of GAL12 and GAL14 must agree byte for byte. The new pictures may differ
from the old encoder at the same Q.

At the original 16×16 and 32×32 partition decisions in the I and forward
anchor pictures, trial symbols update two coders. The original emits
the legal stream. A shadow coder runs the eventual GAL14 geometry and
boundary model, including causal coefficient features and history from
the earlier pictures. Nested transactions journal changed model weights
and restore the initial probabilities, adaptive history, pending bytes
and range state after every trial. The rate term is

```text
8 × change in (emitted bytes + pending byte count)
  + log2(starting range / ending range).
```

This is a fractional cost at the current prefix, not a prediction of
all later frames. The committed branch is replayed. Each shadow anchor
packet, including CRC and final carry, must equal a separate canonical
reparse. Incomplete edge regions still use the 16×16 decisions.
The shortlists, coefficient trellises, distortion measure, lambda, GOP
and B-frame search rules are unchanged. Different anchor references
can still alter later frames. No state from the source is required
at decode time.

## Reproduction

The numerical test uses Python 3 and the sibling
[fixed Q observations](../chroma-sensitivity/) and
[original Q24 records](../chroma/). It checks the recorded identities
and recomputes the exact common supports and rate integrals, not pixels.

```sh
python3 -B check_prices.py
python3 -B check_prices.py --print
```

For a reference build use `codec/xcodec.cpp` and `codec/global_motion.h`
from commit `a831568528d468ca7ddc7b3b06fdf4c38bfbe7a9`. The temporary
patch does not change the checkout. The test below generates all input
samples locally. It checks deterministic output, old path identity,
unaligned picture sizes, multiple anchors, and exact entropy inversion
and display equality with the unmodified reference. It does not
benchmark those generated pictures.

```sh
build=$(mktemp -d)
cp ../../xcodec.cpp "$build/gal14.cpp"
cp ../../global_motion.h "$build/"
patch -s -o "$build/price.cpp" "$build/gal14.cpp" < prices.patch
sha256sum "$build/price.cpp"  # cd5ee481d0e050279eebc731086fc88534c2d6ef66f9baedade3bdb8f97009d1
flags="-std=c++20 -O3 -march=native -ffp-contract=off -Wall -Wextra -Wpedantic -Werror"
g++ $flags "$build/gal14.cpp" -o "$build/gal14"
g++ $flags "$build/price.cpp" -o "$build/price"
python3 -B test_prices.py "$build/gal14" "$build/price"
```

To repeat one observation, set `raw` to the exact headerless 8-bit I420
source, `w h n` to its width, height and frame count, `q` to the recorded
quantizer, and `fps` to its rate as a rational string. Filenames must
be distinct. Use the VMAF executable digest in the original Q24 protocol
and FFmpeg 7.1.6 for comparable reference measurements. Neither is linked
into the codec.

```sh
d=$(mktemp -d)
"$build/price" encode-priced "$raw" "$d/11.x" "$w" "$h" "$n" "$q"
"$build/gal14" refine "$d/11.x" "$d/12.x" "$raw"
"$build/gal14" repack "$d/12.x" "$d/14.x"
"$build/gal14" unpack "$d/14.x" "$d/back.x"
cmp "$d/12.x" "$d/back.x"
"$build/gal14" decode "$d/12.x" "$d/refined.yuv"
"$build/gal14" decode "$d/14.x" "$d/display.yuv"
cmp "$d/refined.yuv" "$d/display.yuv"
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

