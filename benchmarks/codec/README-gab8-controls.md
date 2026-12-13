# GAB8 follow-up: the gap narrowed but did not close

This is a **post-result** comparison, not a blind test. We chose the
[four controls](gab8-controls-plan.json) after seeing the earlier Gale
results and froze them before running these external encodes. We reused
the [recorded candidate measurements](evidence/gab8-results.json) unchanged. All
streams here use one identical native blue_sky validation crop: frames
12–23, 256×144 at (1472,468), 25 fps, I420. No other geometry contributes.

**On the shared primary score interval**, the estimated additional
bytes versus x265 fell from +160.82% to +106.86% at matched PSNR and from
+67.59% to +34.51% at matched SSIM. Against libaom the corresponding gaps
fell from +85.13% to +46.82% and from +87.84% to +50.77%. GAB8-1 is still
larger by every estimate. The control curves only have **two points**
each. The measured AV1 endpoint sizes differ by about 43×, so the
interpolated external margins are particularly uncertain. These are not
measured sizes at identical quality or a claim about other clips.

## Rate change versus each external control

For each row, all three empirical Pareto frontiers (stock, GAB8-1,
control) must overlap across a positive-width range. Both percentage
columns use **exactly that same range** and integrate piecewise-linear
log rates. A single metric is matched at a time; positive means Gale is
larger. B1/B2 is primary. Adding B4 is a separate sensitivity check.

| Control | Bounds | Metric | Common interval | Stock GAL8 | GAB8-1 |
|---|---|---|---|---:|---:|
| x265 slow | B1/B2 | PSNR | 49.233387–51.277311 | +160.82% | +106.86% |
| x265 slow | B1/B2 | SSIM | 0.989957–0.993677 | +67.59% | +34.51% |
| libaom cpu-used 3 | B1/B2 | PSNR | 49.233387–51.277311 | +85.13% | +46.82% |
| libaom cpu-used 3 | B1/B2 | SSIM | 0.989957–0.993677 | +87.84% | +50.77% |
| x265 slow | B1/B2/B4 | PSNR | 47.914970–51.277311 | +192.82% | +121.05% |
| x265 slow | B1/B2/B4 | SSIM | 0.983281–0.993677 | +123.80% | +63.08% |
| libaom cpu-used 3 | B1/B2/B4 | PSNR | 46.327599–51.277311 | +357.72% | +225.13% |
| libaom cpu-used 3 | B1/B2/B4 | SSIM | 0.982224–0.993677 | +272.97% | +167.47% |

## Measured external streams

All four [new measurements](evidence/gab8-controls.json) count entire
elementary streams. Each was decoded, checked for the correct I420 size,
and scored with exact integer error sums, FFmpeg PSNR and SSIM.

| Control | CRF | Bytes | Average PSNR | SSIM All | Observed peak |
|---|---:|---:|---:|---:|---:|
| x265 slow | 4 | 89,463 | 54.288476 | 0.996149 | 3 |
| x265 slow | 14 | 18,996 | 47.914970 | 0.983281 | 6 |
| libaom cpu-used 3 | 1 | 115,511 | 51.543692 | 0.996047 | 8 |
| libaom cpu-used 3 | 8 | 2,710 | 46.132080 | 0.978238 | 9 |

No measured external control meets the primary B1 or B2 peak-error
constraint. Average PSNR and SSIM are not substitutes for that contract.
The comparison is about mean quality, not equal error bounds.

Run from `benchmarks/codec/`:

```sh
python3 -m unittest -v test_gab8_controls.py
python3 gab8_controls.py --verify evidence/gab8-controls.json
# Fresh run using the same pinned original Xiph file as the GAB8 experiment:
python3 gab8_controls.py --inputs INPUTS --out NEW_WORK
```

The script reads the frozen candidate report, not a newly encoded
candidate. It verifies the original prefix and the exact crop hash. Use
the source and tool prerequisites in [the GAB8 experiment](README-gab8.md),
with FFmpeg supporting x265 and libaom. No production codec is modified.
