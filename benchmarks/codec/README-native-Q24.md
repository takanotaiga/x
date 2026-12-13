# Native Q24 comparison on the 104-frame demo

All four candidate points use one fixed quantizer, **not** the same quality.
The HEVC and AV1 controls use their own CRFs. All encoders saw the same
3840×2160, 30 fps, 8-bit I420 samples (SHA-256
`467d93f5dee7835995e4cb187fa08aa4eef907665f3f4aad1f5aa94cdcd4d4d1`).
This is one already-compressed H.264 source, not a test of new footage.
Each row counts its complete independently decodable stream, without a
shared model, base layer, audio or container.

| Measured point | Bytes | YUV PSNR (dB) | YUV SSIM | 4K VMAF |
|---|---:|---:|---:|---:|
| x265 slow CRF 28 | 9,536,936 | 39.900797 | 0.975442 | 99.302645 |
| [x265 slow CRF 29](evidence/control-hevc29-4k-all.json) | 8,479,472 | 39.300843 | 0.972407 | 98.961131 |
| x265 slow CRF 30 | 7,524,101 | 38.702755 | 0.969040 | 98.489425 |
| libaom CPU-used 3 CRF 34 | 11,980,988 | 41.399491 | 0.980993 | 99.764009 |
| libaom CPU-used 3 CRF 44 | 6,419,854 | 38.481150 | 0.967235 | 97.677199 |
| [GAL9](evidence/targets-gal9-4k-all.json) | 10,042,145 | 39.622877 | 0.972005 | 99.064149 |
| [GAL11](evidence/targets-gal11-4k-all.json) | 9,801,954 | 39.657730 | 0.971376 | 99.043361 |
| [GAL12](evidence/targets-gal12-4k-all.json) | 9,823,365 | 39.837878 | 0.972343 | 99.279896 |
| [GAL14](evidence/targets-gal14-4k-all.json) | 9,047,925 | 39.837878 | 0.972343 | 99.279896 |

**Measured:** GAL14 saves 775,440 bytes versus GAL12 with byte-identical
reconstruction (decoded SHA-256
`8c0739a708496b615f4d004e7fd0cce25ac2cef56a5e48054163f2fc4f9f2f6e`).
This does not mean an exact reconstruction of the source.

**Estimated:** using the measured HEVC 28/29/30 and AV1 34/44 frontiers,
interpolate log bytes separately at GAL14's PSNR, SSIM and VMAF. Negative means smaller.

| At GAL14's measured score | vs HEVC | vs AV1 |
|---|---:|---:|
| PSNR | −3.95% | +5.45% |
| SSIM | +6.95% | +11.79% |
| VMAF | −4.38% | −12.72% |

The [follow-up plan](evidence/control-hevc29-plan.json) added only HEVC
CRF 29 after the initial endpoints were known. The earlier HEVC 28/30
estimates for GAL14 were −3.94% PSNR, +6.41% SSIM and −4.50% VMAF;
the JSON also retains those results as `prior_hevc_endpoints_only`.
The AV1 points and estimates are unchanged.

The estimates disagree across metrics. Neither control was directly
measured at matched quality. VMAF is near saturation, and two or three points
are a coarse approximation to a rate curve. There is no extrapolation,
joint quality match, interval-wide BD-rate or universal win here.

## Reproduction

From the repository root with full Git history, set `demo` to the sanitized
MP4 and `vmaf` to the Netflix VMAF CLI 3.2.1. The [protocol](README.md)
documents the tools and scoring. Use an external filesystem with enough
space for multiple 1.3 GB raw references. Build each codec version from
its own published source; use today's benchmark scripts throughout.

```sh
set -eu
w=$(mktemp -d)
build() {
    mkdir "$w/src-$1"
    git archive "$2" codec/xcodec.cpp codec/global_motion.h | tar -x -C "$w/src-$1"
    mv "$w/src-$1/codec/xcodec.cpp" "$w/src-$1/codec/gal$1.cpp"
    g++ -std=c++20 -O3 -march=native -ffp-contract=off "$w/src-$1/codec/gal$1.cpp" -o "$w/gal$1"
}
build 9  6de07c7d98fa088406ba70b3e924183d28cee946
build 11 6be8a4347b35400fec369e656cbb3ebe8522336f
build 12 9068095881c5c5e4c9d6747f5ba2124b9e85440a
build 14 a831568528d468ca7ddc7b3b06fdf4c38bfbe7a9
b=benchmarks/codec
python3 "$b/rd.py" "$demo" "$w/hevc" --only hevc --profile slow --hevc 28,29,30 --vmaf-bin "$vmaf"
python3 "$b/rd.py" "$demo" "$w/aom" --only aom --profile slow --aom 34,44 \
  --single-thread --aom-lag 16 --vmaf-bin "$vmaf"
python3 "$b/rd.py" "$demo" "$w/q9" --only x --partition --x 24 \
  --xcodec "$w/gal9" --single-thread --vmaf-bin "$vmaf"
python3 "$b/rd.py" "$demo" "$w/q11" --only x --super --x 24 \
  --xcodec "$w/gal11" --single-thread --vmaf-bin "$vmaf"
python3 "$b/refine.py" "$w/q11" "$w/q12" --xcodec "$w/gal12" --vmaf-bin "$vmaf"
python3 "$b/repack.py" "$w/q12" "$w/q14" --xcodec "$w/gal14"
for v in 9 11 12 14; do
    python3 "$b/target.py" "$w/q$v" "$w/hevc" "$w/aom" > "$w/targets-gal$v.json"
done
```

The full lossy AV1 control uses **one thread and 16 frames of lookahead**
to bound memory. Do not confuse it with the separate 35-frame-lookahead
lossless control. The most important reproducibility checks are the raw and
decoded digests, stream byte counts and encoder settings. Shared-host timings
are not used to rank compression.
