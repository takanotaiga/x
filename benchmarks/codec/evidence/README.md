# Video benchmark records

**One camera sequence, not a general coding ranking.** The final video-only
remux has SHA-256 `2f2dadc34dd92d66dfad60d207edbb9f2924fa2002c5cd400fa7e644d9bcb2fd`.
Independently extracting each input below from that file matched both the
timestamps and the decoded bytes used in the experiments. The source itself
was already H.264-compressed. We compare encodings of its decoded video,
not compression of the original movie file.

## Exact reconstruction at 3840 × 2160, 30 fps

All reported streams decode to the same 8-bit I420 bytes as the corresponding
reference. The complete 104 frames occupy 1,293,926,400 bytes, SHA-256
`467d93f5dee7835995e4cb187fa08aa4eef907665f3f4aad1f5aa94cdcd4d4d1`.
Sizes include all elementary-stream headers. Negative deltas mean fewer
bytes than the named reference. **The first 8 frames are only a prefix test.**

| Codec (record) | Frames | Preset pair | X bytes | x265 bytes | libaom bytes | vs x265 | vs libaom |
|---|---:|---|---:|---:|---:|---:|---:|
| [GAL7](lossless-gal7-4k-all.json) | 104 | slow | 164,160,475 | 315,012,610 | 311,712,631 | -47.89% | -47.34% |
| [GAL4](lossless-gal4-4k-all.json) | 104 | slow | 171,705,558 | 315,012,610 | 311,712,631 | -45.49% | -44.92% |
| [GAL2](lossless-gal2-4k-all.json) | 104 | slow | 225,061,330 | 315,012,610 | 311,712,631 | -28.55% | -27.80% |
| [GAL1](lossless-4k-all.json) | 104 | slow | 262,309,825 | 315,012,610 | 311,712,631 | -16.73% | -15.85% |
| [GAL2](lossless-gal2-4k-first8-thorough.json) | 8 | thorough | 17,492,553 | 24,965,706 | 25,150,569 | -29.93% | -30.45% |
| [GAL1](lossless-4k-first8-thorough.json) | 8 | thorough | 21,321,074 | 24,965,706 | 25,150,569 | -14.60% | -15.23% |
| [GAL2](lossless-gal2-4k-first8.json) | 8 | slow | 17,492,553 | 26,001,654 | 25,945,249 | -32.73% | -32.58% |
| [GAL1](lossless-4k-first8.json) | 8 | slow | 21,321,074 | 26,001,654 | 25,945,249 | -18.00% | -17.82% |

`slow` = x265 slow / libaom CPU-used 3; `thorough` = veryslow / 1;
`probe` = fast / 7. X does not use the reference preset setting.
Lossless controls use x265 `lossless=1`, libaom CRF 0 and X Q0.
For GAL2 on the first eight frames, a separate Clang 19.1.7 x86-64 build
decoded the GCC SIMD bitstream exactly **and** regenerated it byte for byte.
It used `-O2 -DXCODEC_PORTABLE -fno-vectorize -fno-slp-vectorize -ffp-contract=off`.
This checks those two builds, not portability to every architecture.

For the additional AVC, VP9 and FFV1 controls, see the
[five-reference exact prefix results](exact-table-4k-first8.json).
There, GAL7 used 15,373,351 bytes versus 23,860,874 for x264 veryslow,
34,548,316 for VP9, and 27,260,396 for FFV1. These are the same first
eight decoded frames, not a complete-clip comparison.

## Early lossy tests (v1 only)

The original lossy encoder **needed more bytes** than both controls on both
pilots. These are independent, metric-specific average rate differences over
shared quality ranges, not exact matches on all metrics at once. Positive is
worse. VMAF is close to saturation here. Neither test is a full 4K lossy result.

| Pilot (record) | Metric | Common range | vs x265 | vs libaom |
|---|---|---:|---:|---:|
| [4K × 8, probe](lossy-v1-4k-first8.json) | PSNR | 38.4528–42.4136 | +35.12% | +77.28% |
| [4K × 8, probe](lossy-v1-4k-first8.json) | SSIM | 0.967712–0.9853 | +43.34% | +96.12% |
| [4K × 8, probe](lossy-v1-4k-first8.json) | VMAF | 92.6572–99.0216 | +13.86% | +67.19% |
| [360p × 104, slow](lossy-v1-360p-all.json) | PSNR | 32.8618–38.6459 | +72.50% | +122.45% |
| [360p × 104, slow](lossy-v1-360p-all.json) | SSIM | 0.936385–0.978115 | +83.95% | +144.59% |
| [360p × 104, slow](lossy-v1-360p-all.json) | VMAF | 95.6417–99.6463 | +83.95% | +165.17% |

## Reproducing individual rows

Use the [measurement protocol](../README.md) from the current checkout. Compile
the **codec only** at the indicated revision: [v1](https://github.com/takanotaiga/x/commit/3fec95e66e0450aee63d8db7d0df627f14fc1969),
[GAL1](https://github.com/takanotaiga/x/commit/a1c987a3f59c97680acb86d4a543599b3c9db5d4),
[GAL2](https://github.com/takanotaiga/x/commit/e1bfa6b2e2a97f893513d41347df20e4dd6f7410),
[GAL4](https://github.com/takanotaiga/x/commit/42d3b4ef8521680fb5f5ccc460e4b2a31c002589),
[GAL7](https://github.com/takanotaiga/x/commit/68ccb8e2a82d50ec6f84ccb8e5a3e71f4a971321).
The original translation unit names were
`xcodec.cpp`, `xcodec2.cpp`, `xcodec3merged.cpp`, `gal4.cpp` and `gal7.cpp`.
For GAL7, add `--mix` to `--lossless`. Earlier versions use plain `--lossless`.
Use fresh output directories. For example, from the repository root:

```sh
work=$(mktemp -d)
git archive 42d3b4ef8 codec/xcodec.cpp codec/global_motion.h | tar -x -C "$work"
mv "$work/codec/xcodec.cpp" "$work/codec/gal4.cpp"
g++ -std=c++20 -O3 -march=native -ffp-contract=off "$work/codec/gal4.cpp" -o "$work/xcodec"
python3 benchmarks/codec/rd.py "$demo" "$work/run" --xcodec "$work/xcodec" --lossless --profile slow
python3 benchmarks/codec/combine.py "$work/run"
```

For a prefix record add `--frames 8` and select the table's profile. To repeat
a v1 lossy pilot replace `--lossless --profile slow` with either of:

```text
--profile probe --frames 8 --hevc 20,28,36 --aom 26,34,42 --x 8,12,20,32,52 --vmaf-bin /path/to/vmaf
--profile slow --size 640x360 --vmaf-bin /path/to/vmaf
```

The archived measurements used GCC 14.2, FFmpeg 7.1.6 with x265
`4.1+1-1d117be` and libaom `v3.12.1`, and Netflix VMAF CLI 3.2.1.
Compiler, CPU target, source filename and linked libraries can change
executable digests; timings on shared CPUs are informational. Record files
contain the individual encoded and decoded hashes. A JSON-only check verifies
consistency, not the original measurements; reproducing them requires encoding
and decoding again.
