# Gale GAL8 vs AV2: two small native crops

[Pre-registration](https://github.com/takanotaiga/x/commit/8dbe640df36c5092a3aed49b6ea1e4b4069fb524)
fixed the [protocol](heldout-av2-plan.json), including the crop hashes and
all settings, before encoding. These are additional windows of two previously
seen Xiph sources, not independently sampled footage. This is a short
reference-codec check, not a forecast for complete sequences or a claim
about the best available AV2 compression.

Both codecs start fresh on frames 9–13 inclusive of each source. Each
128×96 center crop retains the original frame rate and sample values;
there is no scaling. The five-frame I420 input has exactly 92,160 bytes.
All sizes below count the complete elementary stream. The test does not
reuse the 640×360 VVC points: they are different inputs.

**AV2 was smaller at comparable quality in both windows.** This does not
depend only on interpolation: on blue_sky, AVM QP 40 used 14,163 bytes
versus 17,586 for GAL8 B1 and scored higher on both PSNR and SSIM.
Its worst sample error was 3, however, versus 1 for GAL8 B1. These
are not equally strict per-sample bounds.

## Separately matched metrics

Each entry shows estimated **GAL8 rate change relative to AV2**, then its
positive-width common score interval. Positive means GAL8 is larger.
PSNR and SSIM are matched independently, not simultaneously. B1/B2 is the
primary comparison; adding B4 is a sensitivity check, not a replacement.
Flat or disjoint ranges are unranked. No extrapolation, VMAF or pooling.

| Source | Bounds | PSNR average (dB) | SSIM All |
|---|---|---:|---:|
| FourPeople | B1, B2 | +77.11% (49.613020–53.448299) | +62.09% (0.993817–0.997135) |
| FourPeople | B1, B2, B4 | +114.73% (46.853023–53.448299) | +95.34% (0.990209–0.997135) |
| blue_sky | B1, B2 | +176.71% (49.641286–53.766016) | +94.41% (0.990765–0.995984) |
| blue_sky | B1, B2, B4 | +202.96% (48.917643–53.766016) | +163.47% (0.986606–0.995984) |

For each metric, discard dominated points and integrate the piecewise
linear log of the byte ratio over the overlap, then convert the mean back
to a percentage. Sparse settings and short clips can make this unstable.
A similar mean metric does not guarantee similar peak error or subjective
quality. A required point failing invalidates the affected comparison.

## Every scheduled operating point

| Source | Encoder | Bytes | PSNR (dB) | SSIM | Peak sample error |
|---|---|---:|---:|---:|---:|
| FourPeople | GAL8 B1 | 24,971 | 53.448299 | 0.997135 | 1 |
| FourPeople | GAL8 B2 | 21,455 | 49.613020 | 0.993817 | 2 |
| FourPeople | GAL8 B4 | 19,205 | 46.853023 | 0.990209 | 4 |
| FourPeople | AVM QP 4 | 31,732 | 69.915816 | 0.999945 | 1 |
| FourPeople | AVM QP 40 | 17,229 | 53.048956 | 0.996811 | 3 |
| FourPeople | AVM QP 16 | 29,366 | 63.722765 | 0.999733 | 1 |
| FourPeople | AVM QP 80 | 4,976 | 46.157549 | 0.988011 | 9 |
| blue_sky | GAL8 B1 | 17,586 | 53.766016 | 0.995984 | 1 |
| blue_sky | GAL8 B2 | 14,689 | 49.641286 | 0.990765 | 2 |
| blue_sky | GAL8 B4 | 13,386 | 46.973428 | 0.985126 | 4 |
| blue_sky | AVM QP 4 | 21,478 | 60.348977 | 0.999061 | 3 |
| blue_sky | AVM QP 40 | 14,163 | 54.747726 | 0.996492 | 3 |
| blue_sky | AVM QP 16 | 20,836 | 60.047879 | 0.998989 | 3 |
| blue_sky | AVM QP 80 | 2,569 | 48.917643 | 0.986606 | 5 |

The [machine-readable report](evidence/heldout-av2-results.json) records
exact inputs, commands, tool and stream hashes, decoded hashes, elapsed
times and a full-frame integer SSE and peak-error audit. GAL8's bound
applies to every Y, U and V sample. AVM QP is not an error bound.

## Reproduction

From `benchmarks/codec/`, verify the recorded coverage, tool identities,
command arguments, integer audit consistency, aggregate PSNR and all
reported interpolations. Verifying JSON does not decode streams again.

```sh
python3 -m unittest -v test_heldout_av2.py
python3 heldout_av2.py --verify evidence/heldout-av2-results.json
```

For a fresh run, use the original Y4M files from the
[pinned Xiph manifest](heldout-near-plan.json), FFmpeg and the official
[AOMedia AVM v1.0.0](https://github.com/AOMediaCodec/avm/tree/v1.0.0)
reference encoder and decoder. See the plan for the original Gale source
revision. Put `avmenc` and `avmdec` in one directory. With independently
rebuilt binaries add `--allow-rebuild`; the report records whether the
actual binary hashes matched the original pins.

```sh
python3 heldout_av2.py --inputs INPUTS --out FRESH_WORK \
  --xcodec /path/to/xcodec --avm-bin-dir /path/to/avm/bin
python3 heldout_av2.py --verify FRESH_WORK/heldout-av2-results.json
```

Use one CPU core, one AVM thread and `cpu-used=9` (the fastest requested
setting). The run allows 180 seconds per encode and 30 per decode within
a 1,500-second overall budget. On Linux it waits for 4 GiB of available
memory before encoding. Timings reflect shared resources; this is not an
encoding-speed benchmark.
