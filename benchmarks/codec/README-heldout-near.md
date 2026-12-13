# Bounded-error transfer check: GAL8 on two Xiph sources

This protocol was [frozen before encoding](https://github.com/takanotaiga/x/commit/7a8c48ba0d8595e575505df7ab1609d1a338d2ab).
It tests a fixed codec on material other than the development demo.
The two Xiph prefixes had already been used for exact-mode evaluations;
they were **not** used to tune this GAL8 bounded-error test. Four windows
do not constitute four independent natural sources.

- **FourPeople:** two adjacent 12-frame conferencing windows at 60 fps.
- **blue_sky:** two adjacent 12-frame natural-scene windows at 25 fps.
- **Seeded stress:** one separate synthetic sequence with translating
  texture, independent noise and a cut. It does not measure generalization
  to real videos.

Each window starts a fresh stream at 640×360. Natural windows use a native
center crop, not scaling. All codecs receive the same 4,147,200 I420 sample
bytes within a case. No source/stream assets are included in the report.
The [frozen manifest](heldout-near-plan.json) pins the source prefixes,
window digests, generator, candidate and ladders. All baselines are lossy;
in particular, x265 CRF 0 and VVenC QP 0 do not request losslessness.

## Interpretation

**Positive means GAL8 needs more bytes.** Each cell below gives the
mean rate change in percent at matched **PSNR / SSIM**, estimated separately.
An empty overlap is marked “–”, not counted as a win, loss or tie.
The primary range uses only B1 and B2. The separate sensitivity range
also includes B4; it must not replace the primary result. VVC is supplementary.
See [all points and intervals](evidence/heldout-near-results.json) and [VVC supplement](evidence/heldout-near-vvc.json) for
per-frame error audits, measured bytes, quality, digests, saturation and
all metric-specific ranges, including secondary VMAF.

### Primary, B1–B2

| Case | AVC | HEVC | AV1 | VVC |
|---|---:|---:|---:|---:|
| FourPeople 0–11 | +0.92 / +13.63 | +13.31 / +18.13 | +3.71 / +9.12 | +19.23 / +19.24 |
| FourPeople 12–23 | +7.24 / +15.78 | +12.72 / +13.99 | +7.69 / +11.57 | +26.36 / +25.52 |
| blue_sky 0–11 | – / – | – / +15.80 | +22.72 / +47.09 | +14.56 / – |
| blue_sky 12–23 | – / – | +15.83 / +15.86 | +25.98 / +42.95 | +13.20 / – |
| Synthetic stress | +1.37 / +4.50 | -1.36 / -0.21 | +1.28 / +2.03 | +5.97 / +5.18 |

### Sensitivity, B1–B4

| Case | AVC | HEVC | AV1 | VVC |
|---|---:|---:|---:|---:|
| FourPeople 0–11 | +14.24 / +23.93 | +20.74 / +26.10 | +32.97 / +50.13 | +19.23 / +19.24 |
| FourPeople 12–23 | +30.81 / +38.06 | +25.69 / +29.74 | +50.16 / +50.38 | +27.31 / +27.74 |
| blue_sky 0–11 | – / – | – / +15.80 | +74.85 / +80.99 | +14.56 / – |
| blue_sky 12–23 | – / – | +15.83 / +15.86 | +65.22 / +76.44 | +13.20 / – |
| Synthetic stress | +6.22 / +9.14 | -0.01 / +1.12 | +3.69 / +5.44 | +13.35 / +9.00 |

Take particular care with blue_sky versus HEVC. Frames 0–11 have
no shared PSNR interval and only 0.000005 of SSIM overlap. Frames
12–23 have only 0.184 dB of PSNR overlap. These intervals are too
narrow to support a general ranking. The VVC comparison is similarly
fragile on blue_sky 0–11: just 0.0303 dB of PSNR overlap. Neither
blue_sky window has a shared VVC SSIM interval.

The mean is the integral of piecewise-linear log-byte differences on the
positive-width intersection of the two empirical Pareto frontiers, divided
by that interval's width, then converted back to percent. This is not cubic
BD-rate. A small common interval can be unstable. A match on one metric
does not imply a joint match, an equal maximum error, or perceptual equality.
A flat or saturated VMAF curve cannot establish equivalence. No result here
is an estimate for the full source videos or typical delivery rates.

## Reproduction

Run from `benchmarks/codec/`. The checker needs Python 3.11+ and the
repository's companion modules. It checks the protocol and case hashes,
ladder coverage, integer frame audit consistency, aggregate PSNR and all
reported interpolations. It does not independently decode a JSON record.

```sh
python3 -m unittest -v test_heldout_near.py
python3 heldout_near.py --verify evidence/heldout-near-results.json evidence/heldout-near-vvc.json
```

For a full rerun, put the two Y4M files linked in the manifest under
`INPUTS/` with their original basenames. Either the full file or the exact
first 24 complete Y4M frames including original headers works. A remux
with changed headers does not. Use FFmpeg/ffprobe with x264, x265, libaom
and VVC probing support; the VMAF CLI with its built-in `vmaf_v0.6.1`;
and a directory containing both `vvencapp` and `vvdecapp`. For the original
candidate build see the manifest's source revision. A different binary or
compiler can produce different digests. Use a fresh work directory.

```sh
python3 heldout_near.py INPUTS WORK --xcodec /path/to/xcodec \
  --vmaf-bin /path/to/vmaf --vvc-bin-dir /path/to/vvc/bin
python3 heldout_near.py --verify WORK/heldout-near-results.json WORK/heldout-near-vvc.json
```

To schedule smaller serial batches, repeat the first command with
`--only x x264 hevc`, then `--only vvc`, then `--only aom`, using the same
paths. Do not run multiple writers in one work directory. On Linux,
`--min-free-mib 4096` waits for available memory before each encode.
The core report requires all 60 GAL8, AVC, HEVC and AV1 points.
The separate VVC supplement requires all 15 remaining points and pins
the core report by SHA-256. To verify both, pass both JSON paths as
shown above. Existing points are checked against the source, plan, binary and stream hashes and
command arguments before reuse. A fresh rerun is required to independently
reproduce the decoding and the quality measurements.
