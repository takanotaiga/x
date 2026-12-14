# Rays: extrapolating 8×8 intra children from causal edge slopes

**Rejected at the local screen.** The targeted children mattered:
deleting their direction and residual syntax for free would remove
27–51% of complete GAL14 files at the analyzed scores. But trying
four ways to extrapolate the decoded edge slopes saved only **748.5
equivalent bytes before signaling** across 403,111 stock file bytes.
With flags, choices and framing, estimated rate increased in all six
comparisons. No format or decoder change, transfer or retuning.

## Complete-file accounting

All cells are relative to GAL14. Negative means smaller. AV1 and HEVC
are measured from actual files. Free deletion and charged are
**estimates**, assuming the original display scores and entropy
prefixes remain valid. Local SSE does not guarantee equal display
quality. No new reconstruction was propagated into subsequent
children, references, restoration or display filters.

| Input | Score | Common interval | Free deletion | Charged | AV1 | HEVC |
|:--|:--|:--|--:|--:|--:|--:|
| husky | PSNR | 25.768038–36.588068 | -27.36% | +0.42% | -24.41% | -10.61% |
| husky | SSIM | 0.846787–0.975516 | -29.13% | +0.53% | -27.50% | -18.25% |
| mother_daughter | PSNR | 36.499908–42.840501 | -38.11% | +4.16% | -30.74% | -14.15% |
| mother_daughter | SSIM | 0.928795–0.976139 | -38.03% | +4.26% | -33.74% | -12.76% |
| students | PSNR | 33.177434–40.805966 | -51.39% | +2.19% | -31.08% | -20.20% |
| students | SSIM | 0.888417–0.973170 | -51.47% | +2.35% | -33.33% | -20.45% |

For PSNR average and SSIM All separately, discard dominated points,
linearly interpolate log total bytes over the intersection of all five
curves, integrate and exponentiate the difference in means. All six
ranges met the [predeclared](protocol.md) overlap requirements.
The 12% free-deletion test passed; the required 8% charged reduction
failed on every row.

## Why the opportunity did not translate

Original-predictor trials passed all **11,071** stock child checks.
Of the 44,284 alternatives, at most one per child can replace the
original. The 967 winners meet non-increasing pre-restoration SSE
and pay for their two-bit choice before the common enable flag.
Distance means the inverse-distance blend, hybrid its average with
the original. The SSE column refers only to the eligible luma blocks.

| Input | Eligible | Improved | Top | Left | Distance | Hybrid | SSE Δ |
|:--|--:|--:|--:|--:|--:|--:|--:|
| husky | 4,897 | 495 | 25 | 105 | 129 | 236 | -0.53% |
| mother_daughter | 2,226 | 151 | 28 | 20 | 37 | 66 | -1.06% |
| students | 3,948 | 321 | 31 | 64 | 87 | 139 | -0.64% |

Equivalent bytes across four Q points per input, not quality matches:

| Input | GAL14 files | Direction | Residual | Gross reduction | Choices, flags & framing | Net cost |
|:--|--:|--:|--:|--:|--:|--:|
| husky | 336,869 | 1,301.8 | 80,546.2 | 316.2 | 1,299.4 | +983.1 |
| mother_daughter | 20,071 | 667.4 | 7,049.0 | 146.6 | 879.5 | +732.9 |
| students | 46,171 | 1,243.8 | 22,427.8 | 285.7 | 1,137.2 | +851.6 |

The child **residual**, not its direction bit string, dominates.
Even if all signaling were free, gross savings with this choice
rule amounted to just 0.19% of the 12 stock files in aggregate.
This is a result about this local estimator, not a general limit
on intra prediction or entropy modeling.

## Which geometry changed?

Ordinary Gale can choose 13 fixed spatial child predictors. Here
each eligible 8×8 luma child gets two edge slopes, estimated from
the **reconstructed** 8×4 strip immediately above and 4×8 strip
immediately to its left. Use only children with both strips and an
original spatial choice, whether from an angular parent or a local
motion subdivision. No upper-right, future or original pixels enter
the slope fit.

For a 2×2 cell, sum both tangential first differences to get g and
both inward differences to get h. For each strip, calculate
clamp(round(32 Σgh / (4096 + Σgg)), −64, 64), a slope in units of 1/32.
Project the closest reconstructed line along that slope at each pixel,
using clamped linear interpolation. Four candidate predictions share
the same geometry:

1. Top ray only.
2. Left ray only.
3. Blend the two, weighting each side inversely by distance.
4. Average that blend and the original selected predictor.

## How a local trial is priced

The meter is a **read-only experiment**, not a production encoder or
new bitstream. First consume the real child direction or motion bins.
From this common prefix, do the following for the original prediction
and all four alternatives:

* Quantize and encode the residual with the stock 8×8 routine using
  copied current base probabilities, Q step and activity. Use a
  temporary packet to pass its symbols through the regular repacker.
  Check the regenerated base payload, coefficients and count. That
  scratch packet and its flush are not part of the candidate price.
* Replay those symbols from the actual starting packed range and
  entropy history. Journal adaptive weight updates and undo
  them in reverse order. Restore all other model state. Real picture
  buffers remain unchanged.
* Count the change in emitted and pending bytes ×8 plus
  log₂(start range / end range). Reconstruct, round and clip the
  child before comparing squared error against the source.
* On the original prediction, require the same coefficient count,
  ending range, fractional price and every pixel as the actual stock
  decode. Check observed span prices against sums over individual bins.

Keep the cheapest alternative only if it does not increase local SSE
and saves more than the two selector bits. Always keep the original
direction or motion syntax. Separately charge one flag per eligible
child, 16 extra profile bytes, plus 13 framing bytes and a seven-bit
padding allowance per picture. Untouched syntax, packet lengths,
termination, restoration and display are included in the stock file.
The free-deletion diagnostic instead removes both child direction
and residual without any replacement. It is not a bound for a codec
that changes partitioning or subsequent predictions.

## Reproduce

The [protocol](protocol.md) and all pre-score code and dependencies
are covered by [the manifest](freeze.sha256), SHA-256
`1b70fb49a39b30864b4e38f5434711f6d1342de8b1847cf25febf3785ffc21fa`.
Replay the [aggregate evidence](evidence.json) from the repository
root without media:

```sh
e=codec/experiments/rays
sha256sum -c "$e/freeze.sha256"
python3 -B "$e/audit.py"
```

For a full development rerun, use private scratch. Original system:
Linux x86-64, GCC 14.2 and FFmpeg 7.1.6. Builds can change hashes.

```sh
d=$(mktemp -d)
mkdir "$d/build"
sh "$e/build.sh" "$d/build"
python3 -B "$e/screen.py" smoke "$d/build" "$d"
python3 -B "$e/screen.py" acquire "$d/build" "$d/dev"
python3 -B "$e/screen.py" measure "$d/build" "$d/dev"
python3 -B "$e/audit.py" "$d/dev/evidence.json"
```

Use the first nine native 352×288 I420 pictures per input from the
[Xiph collection](https://media.xiph.org/video/derf/). These inputs
were named as possible reserves in earlier protocols, but not acquired
or scored in those studies. They are now development data. Settings:
GAL14 Q14/24/42/72, libaom CPU3 lag 16 CRF20/32/46/60, x265 slow
CRF16/26/36/46 (info SEI off). All 36 actual files were independently
decoded. All 12 GAL14 packet walks and CRCs were checked, unpacks
matched GAL12 bytes, native and portable meter counters agreed and
both displays matched stock exactly.

Statistics rows are grouped in display order, two per frame (angular,
then spatial child of a motion parent). The columns are eligible,
chosen, top, left, distance, hybrid, original SSE, trial SSE, direction
bits, residual bits, gross reduction bits. No video or coded data is
stored in this experiment directory.
