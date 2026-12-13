# CQA1 across three fixed quantizers

**Color correction helped the base, but did not close the external gap.**
The entire file cost **5.26% more** than x265 slow at matched SSIM on
the strip. On FourPeople it cost **18.11% more** at matched PSNR and
**17.33% more** at matched SSIM. There is no same-input BlueSky ladder
here. No change to the codec default, no new full-frame 104-picture run.

The [protocol](protocol.json) was fixed before running Q20 and Q28
(SHA-256 `22f7c2d485b4f1b0df5d2b75445fad408d2ca09d7f6b4954b6ac05ca41ce5912`).
It reuses the published [Q24 observations](../chroma/cq1-results.json),
including both additional natural clips. The clips were seen during
earlier codec work. They test sensitivity to a fixed encoder, not
generalization to unseen videos. We did not pick a quantizer after
scoring. The two-step calibration inside the existing CQA1 encoder is
unchanged: fit coefficients to each source, then price its serialized
alternatives. Each standalone capsule contains everything needed for
decoding, including the entire original GAL14 file.

## Same-input external comparison

Signed change in mean log rate converted to a percentage. Negative means
smaller. For **each row** all three curves use the exact same quality
interval. Linearly interpolate natural log of total bytes over the
measured metric, split at all interior knots, integrate by trapezoids
and divide by interval width. Report 100 times the exponential of the
difference in means, minus 100. No extrapolation, joint-metric claim,
or averaging across inputs. Sparse three-point curves have substantial
interpolation uncertainty.

| Input | Metric | Common range | CQA1 vs GAL14 | GAL14 vs x265 | CQA1 vs x265 |
|:--|:--|:--|--:|--:|--:|
| Strip | PSNR | 39.814598–41.554083 | −1.28% | −2.54% | −3.79% |
| Strip | SSIM | .969673–.978186 | −4.25% | +9.94% | +5.26% |
| FourPeople | PSNR | 40.222866–41.142947 | −1.73% | +20.19% | +18.11% |
| FourPeople | SSIM | .965731–.969668 | −5.36% | +23.98% | +17.33% |

The previous [x265 slow controls](../../REPACK_RESULTS.md) use CRF
26/28/30. The Q20 FourPeople scores are **above** that ladder: no
external estimate is made at those endpoints. The stop rule required
at least 5% savings on both metrics on both inputs. It failed. There
are no external AV1 or VMAF control curves in this study.

## Direct measurements

The strip is a native-width 3840×304 crop, rows [928, 1232), first
33 frames at 30 fps. The other clips are FourPeople 1280×720 at 60 fps
and BlueSky 1920×1080 at 25 fps, each over the first 24 frames. Every
arrow goes from the complete GAL14 file to its complete CQA1 wrapper.
Scores use FFmpeg PSNR average in dB and SSIM All on 8-bit I420. All
VMAF observations use the default `vmaf_v0.6.1`, not the full-frame 4K
model. VMAF was measured on both decodes, not inferred from luma equality.

| Input | Q | Total bytes | PSNR | SSIM | VMAF both |
|:--|--:|--:|--:|--:|--:|
| strip | 20 | 381,524 → 381,673 | 41.554083 → 41.621247 | 0.978186 → 0.979155 | 97.395608 |
| strip | 24 | 311,810 → 311,967 | 40.591998 → 40.658255 | 0.973362 → 0.974535 | 95.152033 |
| strip | 28 | 262,433 → 262,591 | 39.758212 → 39.814598 | 0.968485 → 0.969673 | 92.628124 |
| FourPeople | 20 | 82,925 → 83,065 | 41.580522 → 41.670633 | 0.971039 → 0.972037 | 93.705416 |
| FourPeople | 24 | 69,574 → 69,715 | 40.817062 → 40.907758 | 0.967644 → 0.968799 | 92.327356 |
| FourPeople | 28 | 60,145 → 60,288 | 40.134596 → 40.222866 | 0.964447 → 0.965731 | 90.964165 |
| BlueSky | 20 | 294,089 → 294,229 | 41.850391 → 42.025588 | 0.975370 → 0.976365 | 99.720038 |
| BlueSky | 24 | 242,435 → 242,579 | 41.071777 → 41.248805 | 0.972539 → 0.973699 | 99.677057 |
| BlueSky | 28 | 203,109 → 203,260 | 40.378652 → 40.556015 | 0.969589 → 0.970908 | 99.340392 |

All nine capsules extracted to the exact input GAL14 byte sequence,
and all nine standalone displays preserved every luma byte. At Q20
the SSIM lifts were +.000969 (strip), +.000998 (FourPeople) and
+.000995 (BlueSky). None reaches the predeclared +.001 cutoff. Q24 and
Q28 pass the internal screen on all clips. A small positive correction
is not the large rate improvement sought here.

When only the two internal curves define the common range, estimated
CQA1 rate changes versus GAL14 are:

| Clip | PSNR | SSIM | VMAF |
|:--|--:|--:|--:|
| Strip | −1.28% | −4.25% | +0.05% |
| FourPeople | −1.78% | −5.33% | +0.20% |
| BlueSky | −4.29% | −7.27% | +0.07% |

The VMAF costs are the extra bytes for an unchanged luma signal.
See [rates.json](rates.json) for each interval. The
[observations](observations.json) include packet accounting, hashes
and per-stage times for all six new points. At Q24, the initial
intra picture and subsequent forward anchor packets together occupy
52.16% of GAL14 on the strip, 78.10% on FourPeople and 74.89% on
BlueSky. This describes potential work on prediction and coding,
not measured savings.

## Work and timing

Single-worker Linux runs on CPU 3, nice 12, 768 MiB virtual memory
limit per codec process. GCC 14.2, Xeon Platinum 8573C, shared host.
The production column sums measured encoder, refinement, repack, base
decode and fitting wall seconds. It excludes checks and metric computation.
Standalone decode includes decompressing the embedded GAL14. These are
individual observations, not throughput guarantees.

| Input | Q | Production s | Of which fit s | Standalone s | Standalone peak RSS KiB |
|:--|--:|--:|--:|--:|--:|
| Strip | 20 | 47.572 | 8.480 | 11.948 | 170900 |
| Strip | 28 | 41.052 | 8.240 | 11.887 | 170668 |
| FourPeople | 20 | 21.733 | 4.573 | 6.119 | 97672 |
| FourPeople | 28 | 26.909 | 4.577 | 5.989 | 98248 |
| BlueSky | 20 | 61.735 | 9.641 | 19.976 | 215460 |
| BlueSky | 28 | 59.987 | 9.550 | 13.182 | 215300 |

## Reproduce

The numerical check needs only Python 3 and the adjacent `../chroma/`
Q24 records, not any media or codec. It checks the fixed protocol,
the recorded stream identities, chargeable byte totals, luma score
invariants, all common ranges and mean log-rate differences. It does
not re-decode videos. Print the precise supports with `--print`.

```sh
python3 -B check.py
python3 -B check.py --print
```

For a direct replay, use the pinned C++ sources in the
[original lab](../chroma/README.md) and build its `xcodec` and `cq1`
as documented. The example below requires the same unpadded 8-bit
I420 FourPeople input (first 24 frames, 60 fps), the pinned VMAF
binary and FFmpeg 7.1.6. No original or reconstructed pixels are
distributed. Use a new empty scratch directory and distinct paths.
For other cases replace geometry, count, tag, Q and source according
to the [Q24 manifest](../chroma/cq1-frozen.json) and
[protocol](protocol.json). `verify.py` is intentionally strict:
different encoders or builds can produce a different hash.

```sh
d=$(mktemp -d)
"$build/xcodec" encode-super "$raw" "$d/11.x" 1280 720 24 20
"$build/xcodec" refine "$d/11.x" "$d/12.x" "$raw"
"$build/xcodec" repack "$d/12.x" "$d/14.x"
python3 -B ../chroma/study.py fit --xcodec "$build/xcodec" --cq1 "$build/cq1" \
  "$d/14.x" "$raw" "$d/out.cqa"
python3 -B verify.py FourPeople 20 "$raw" "$d/out.cqa" \
  --xcodec "$build/xcodec" --cq1 "$build/cq1" \
  --bench ../../../benchmarks/codec --vmaf /path/to/vmaf
```

The verifier checks source and complete capsule hashes, embedded
packet CRCs and GAL14 identity, both standalone display hashes, every
luma plane byte for byte, and recomputes FFmpeg and VMAF scores.
These are research tools for known inputs, not general file validators.

