# Relay: can a causal patch cache replace whole YUV residuals?

**No, on this development set.** The search visited 5,940,696
candidate patches for 5,326 eligible records. Only **seven** would
have saved bits after paying for position, color shifts and outgoing
activity, **before** charging flags and framing. Even a generous free
replacement estimate saved at most **1.37%** of an entire file at
matched scores. The 12% optimistic and 8% charged gates both failed.
No format, encoder change or transfer was attempted.

## Rate estimates and measured controls

All cells are relative to **stock GAL14**. Negative means smaller.
Free pooled and charged are hypothetical rates, assuming unchanged
display scores. Only GAL14, AV1 and HEVC were actually encoded and
decoded. The assumptions ignore future changes to the dictionary,
prediction loop, entropy contexts, restoration and display filters.
A local SSE test cannot guarantee unchanged displayed PSNR or SSIM.

| Input | Score | Common interval | Free pooled | Charged | AV1 | HEVC |
|:--|:--|:--|--:|--:|--:|--:|
| bridge_far | PSNR | 36.006149–39.541338 | -1.37% | +4.61% | -40.82% | -11.47% |
| bridge_far | SSIM | 0.874731–0.925019 | -1.26% | +4.19% | -34.98% | -13.15% |
| pamphlet | PSNR | 35.480801–42.929496 | -0.59% | +2.90% | -27.27% | -12.40% |
| pamphlet | SSIM | 0.946588–0.982708 | -0.62% | +3.03% | -27.29% | -7.75% |
| sign_irene | PSNR | 33.346919–41.384264 | -0.76% | +2.68% | -34.15% | -18.10% |
| sign_irene | SSIM | 0.899335–0.972449 | -0.83% | +2.94% | -39.58% | -15.75% |

Match PSNR average and SSIM All independently. Remove dominated
measurements and integrate piecewise-linear log total bytes on the
common interval of all five curves. Report the exponential of mean
log differences minus one. All six intervals met the minimum width
and knot count. No extrapolation and no claim of a joint visual match.

## Where the opportunity disappeared

Counts pooled across four independently coded files per input:

| Input | Eligible | Tried | Pooled hits | Per-plane hits | Used | Same picture | Earlier picture | Shifted |
|:--|--:|--:|--:|--:|--:|--:|--:|--:|
| bridge_far | 1,637 | 968,990 | 106 | 63 | 2 | 1 | 1 | 1 |
| pamphlet | 1,104 | 486,617 | 66 | 60 | 2 | 1 | 1 | 1 |
| sign_irene | 2,585 | 4,485,089 | 88 | 73 | 3 | 1 | 2 | 2 |

The candidate matched per-plane errors on 196 records, but nearly
all were already cheap. Across the 12 GAL14 files the seven
economical hits remove just 315.78 bits of stock payload. Their
replacement costs 160 bits. The resulting **19.47 equivalent bytes**
saved before flags are negligible next to 96,768 actual file bytes.

| Input | GAL14 files | Payload removed | IDs, shifts, activity | Flags & framing | Net cost |
|:--|--:|--:|--:|--:|--:|
| bridge_far | 26,107 | 6.7 | 6.0 | 768.1 | +767.4 |
| pamphlet | 25,189 | 10.9 | 5.5 | 701.5 | +696.1 |
| sign_irene | 45,472 | 21.9 | 8.5 | 886.6 | +873.2 |

These are equivalent bytes summed over all Q settings, not matched
rates. Totals use unrounded charges. Optimizing how to signal a hit
would not recover the missing opportunity here. The result concerns
whole-region copies with per-plane shifts, not smaller patches, patch
prediction with additional residuals or general dictionary coding.

## Which patches were available?

The stock encoder searches adjacent references and intra directions.
Its earlier [phrase screen](../phrase-screen/) asked about identical
8×8 spectral level vectors. Relay instead indexes **pixels**. At the
end of each 32×32 region, cache the full reconstructed 8-bit YUV
region before in-loop restoration, in coding order (0,8,4,2,1,3,6,5,7).
A 512-slot circular buffer holds about five CIF pictures. The completed
part of the current picture is available, but no portion of the
current region is inserted before it finishes. This also prevents
a split child from supplying a sibling in the same 32×32 region.

A nonskipped joint 32×32 record can use any cached region; a 16×16
record can choose any of nine subpatches at multiples of eight luma
samples. Include both spatial and temporal coding modes, Y, U and V.
For each plane choose the closest integer to mean(source − patch),
ties toward zero, subject to every corrected sample remaining in
range. This is the minimizer of a convex quadratic for a constant shift
without saturation. Compare the error with the actual local decoder
output, before restoration. The exhaustive search only breaks off
a candidate when its partial squared error already exceeds the entire
pooled error budget. It never inserts a source patch.

* **Free pooled** removes the whole record of every hit that does no
  worse on summed YUV SSE, without charging even the index, mode or
  motion. The enclosing 32×32 split decision stays. This is a generous
  diagnostic for a fixed set of patches, **not** a general upper bound.
* **Charged** also requires each plane individually not to get worse.
  Keep the existing merge, motion and mode syntax. Replace only the
  following YUV payload if it costs more than the cheapest acceptable
  replacement: nine slot bits, four more for a 16×16 subpatch, signed
  gamma-coded shifts and four outgoing activity bits. Count child
  predictors inside the replaced payload. Always pay a flag for each
  eligible record, 16 profile bytes and 13 bytes plus seven padding
  bits per picture. No fallback to the original price when this loses.

## Reproduce

The [predeclared protocol](protocol.md), code and measurement helpers
are covered by [this manifest](freeze.sha256) with SHA-256
`560ef64c732e675f1e676e1d638e60f1ff24ad648d117564077c84df30aa2c05`.
Use [the aggregate evidence](evidence.json) without source media:

```sh
e=codec/experiments/relay
sha256sum -c "$e/freeze.sha256"
python3 -B "$e/audit.py"
```

Full development run in private scratch (Linux x86-64, GCC 14.2,
FFmpeg 7.1.6 in the original test):

```sh
d=$(mktemp -d)
mkdir "$d/build"
sh "$e/build.sh" "$d/build"
python3 -B "$e/screen.py" smoke "$d/build" "$d"
python3 -B "$e/screen.py" acquire "$d/build" "$d/dev"
python3 -B "$e/screen.py" measure "$d/build" "$d/dev"
python3 -B "$e/audit.py" "$d/dev/evidence.json"
```

The synthetic repeating-pattern smoke test selected 322 of 788
eligible records, exercising both same-picture and prior-picture hits.
It is not included in the real-input gate. The three development
sequences are first-nine-frame native 352×288 I420 excerpts from the
[Xiph collection](https://media.xiph.org/video/derf/). The run used
GAL14 Q14/24/42/72, libaom CPU3 lag16 CRF20/32/46/60 and x265 slow
CRF16/26/36/46 (info SEI off). Every full file was decoded separately.
The stock packet walk checks lengths, order, CRCs and full consumption.
All GAL14 files unpacked to the original GAL12 bytes, both native and
portable meters agreed on every counter and reproduced the unmodified
stock display. No audio, raw media or bitstreams are included.

The two statistics rows per display picture are 16×16 then 32×32.
Fields are covered, eligible, candidate count, pooled hits, per-plane
hits, selected, selected same-picture, selected earlier-picture,
selected with shift, replacement bits, record bits, payload bits,
free-pooled bits and removed payload bits. The last four are
fractional prices from the actual range coder: eight times consumed
bytes plus log₂(range before / range after). Each measured span is
cross-checked against the sum of per-bin charges.
