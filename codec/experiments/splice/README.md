# Splice: one transform per residual

**Rejected on development.** Changing a whole-block DCT into disjoint
spatial bands helped at some local decisions but did not materially
reduce complete files. Of four comparisons with enough common quality
range, SPL14 was between **0.17% smaller and 0.19% larger than GAL14**.
All four were larger than the pooled Gale control. Two additional
comparisons lacked the minimum SSIM span. The reserved transfer set
was not acquired, and no stock profile was changed.

## Complete-file results

Positive means SPL14 used more bytes. Compare PSNR average and
SSIM All separately. Discard dominated measurements, interpolate
natural log total bytes versus score, integrate on shared support,
and report the exponential of the difference of means minus one.
Pooled Gale combines the observed GAL11–14 points before interpolation;
it is not an oracle that takes the minimum of continuous curves.
The external controls were libaom CPU 3 and x265 slow. No same-CRF
or extrapolated comparisons.

| Input | Matched score | Common interval | vs GAL14 | vs pooled Gale | vs AV1 | vs HEVC | Free flag vs GAL14 |
|:--|:--|:--|--:|--:|--:|--:|--:|
| bowing | PSNR | 39.843919–44.580557 | +0.19% | +2.63% | +37.98% | +15.44% | +0.05% |
| bowing | SSIM | 0.972904–0.984855 | ineligible | n/a | n/a | n/a | n/a |
| hall_monitor | PSNR | 37.055827–40.194644 | -0.17% | +0.83% | +82.81% | +12.25% | -0.40% |
| hall_monitor | SSIM | 0.939900–0.956440 | ineligible | n/a | n/a | n/a | n/a |
| mad900 | PSNR | 36.581276–41.535638 | -0.09% | +0.82% | +53.23% | +22.85% | -0.18% |
| mad900 | SSIM | 0.936423–0.970276 | +0.15% | +1.19% | +70.55% | +23.10% | +0.06% |

The last column is **diagnostic only**. Keep every chosen transform
and all later prices fixed but credit back the measured selector
cost. This is neither a bitstream nor a bound for other strategies.
Even removing this charge leaves the best apparent saving at 0.40%.
No qualified row achieved the [required](protocol.md) 8% reduction
against both Gale controls and no external regressions. The SSIM spans
on bowing and hall_monitor were 0.011951 and 0.016540, below 0.020.

## Were the new transforms actually used?

Yes: 402 of 1,888 eligible residuals over 12 SPL14 files. Entries
are lifted/eligible counts aggregated over Q 14, 22, 34 and 50.
A single non-skipped 32×32 luma region can also produce two 16×16
chroma decisions. Shares are of the **entire** set of SPL14 bytes
for that input, not of just the selected blocks.

| Input | Lift 16×16 | Lift 32×32 | Selector bits | Selector share |
|:--|--:|--:|--:|--:|
| bowing | 75/289 | 16/46 | 236.0 | 0.158% |
| hall_monitor | 112/1,013 | 83/219 | 657.3 | 0.212% |
| mad900 | 103/287 | 13/34 | 255.1 | 0.081% |

The charged flag length is measured in the packed decoder as
8 × cursor advance + log₂(range before / range after) per bin.
The small fraction spent on flags and the mixed results without
them argue against simply replacing the selector coder as a route
to the target. They do not rule out a different transform or a
better model for the detail bands.

## How it works

This is not [the seam-only lift](../lapped-screen/),
[temporal lifting](../temporal-volume/) or
[a second paid anchor](../shelf/). The original whole-block cosine
transform and the new spatial pyramid are **alternatives**, not two
coded copies. An eligible 16×16 or 32×32 residual contains exactly
256 or 1,024 coefficients either way. Smaller transforms, skipped
blocks and all motion and display-filter algorithms stay available.

1. Work on Q4 residuals. Pair each even sample E and odd sample O:
   H = O−E, L = E + floor((H+1)/2). Apply these shears in order:
   L −= R(ΔH/32), H −= R(ΔL/4), L −= R(ΔH/32).
   Δ is the next sample minus the previous, with even reflection for
   L and odd reflection for H. R rounds ties toward positive infinity.
   The middle shear targets the high-pass component of a linear ramp.
   Because each update uses the other, unchanged array, reversing and
   adding all updates restores the input exactly.
2. Split rows then columns, recurring only on the upper-left LL until
   it is 8×8. Apply an 8×8 integer cosine transform within each leaf
   tile. Per split the nominal 2D normalization is 2 for LL, 1 for
   mixed bands and ½ for HH. Combine the factors in the transform
   shifts. Quantization and cosine rounding are **not** reversible.
3. In the encoder, try each basis using a separate copy of the
   current arithmetic state, including carry propagation, contexts,
   activity and the transform-selection bin. Each trial fully overwrites
   its own destination before scoring visible post-clip SSE plus the
   stock bit penalty. On a tie keep the ordinary basis. Write only the
   winning residual. Selection is local at the base stream, **not**
   an oracle optimizing the final packed stream or display filters.
4. Repack and decode the chosen syntax, suppressing the whole-DCT
   edge cues for lifted residuals. The decoder needs only the stream.
   Its two diagnostic rows on SPL14 decode are 16×16 and 32×32:
   flag count, lifted count, fractional bit charge. They carry no
   reconstruction data.

## Verification

The [protocol](protocol.md), C++ code, inputs, settings and analysis
were fixed before acquisition. The initial manifest SHA-256 was
`6ebb026055cbd55274b22b60929a65f46712d6db51f19e857d747a27c637a61c`.
One pre-score build correction added `-I"$e"` to the standalone check
compile, so the patched file in the build directory could include
`splice.hpp`. This changed only `build.sh` (old SHA-256
`602d9f7b0856f8e2e377b2cc97e4b9022c42ae2929a1494af59744b85878656a`).
The [scored manifest](freeze.sha256) hashes to
`68a7db9ef989d76802ac8d65109bf39ced1da25ad3df60ef5ddc78e8a7f61809`.

GCC 14.2, Linux x86-64, FFmpeg 7.1.6. The integer split and inverse
passed 4,096 tests, including constants, impulses, alternating extremes
and random residuals. Five standalone synthetic CLI groups cover
partial edges, tails and malformed files. This is a **lossy-only**
research format with its own `SPL` magic; width and height must each be at least
32 and divisible by four. It rejects Q=0. No change to the
stock tree, defaults or lossless path.

Real inputs: first nine native 352×288 I420 frames from each of
three [Xiph test sequences](https://media.xiph.org/video/derf/).
The harness verified complete packet order, lengths, CRCs and file
sizes on 96 GAL/SPL files, plus 24 external elementary streams decoded
to the same geometry. All 48 unpacked parents matched exactly, as did
the decoded displays across repacking. The 12 SPL14 displays and flag
counters were identical in a separate portable decoder build. No raw
input, encoded stream or decoded frame is in the [evidence](evidence.json).

## Reproduce

From the repository root, replay the aggregates without media:

```sh
e=codec/experiments/splice
sha256sum -c "$e/freeze.sha256"
python3 -B "$e/review.py"
```

Build in a separate directory, run checks, then repeat development:

```sh
d=$(mktemp -d)
mkdir "$d/build"
sh "$e/build.sh" "$d/build"
"$d/build/check"
python3 -B "$e/test.py" "$d/build"
python3 -B "$e/run.py" acquire "$d/build" "$d/dev" development
python3 -B "$e/run.py" measure "$d/build" "$d/dev" development
python3 -B "$e/review.py" "$d/dev/evidence.json"
```

Hashes and library codec outputs may vary with the build. The
comparison is limited to these short clips and encoder settings.
