# GAL14 on the full native benchmark

This is **one ordinary lossy operating point**, not a result for the
lossless profiles. On the private 3840×2160, 30 fps, 104-frame I420 source,
GAL14 compresses the existing GAL12 Q24 stream by **775,440 bytes (7.89%)**
without changing any reconstructed sample. It does **not** beat x265 slow
simultaneously on quality and size by the metrics below.

| Profile | Bytes | PSNR average (dB) | SSIM All | VMAF 4K |
|:--|--:|--:|--:|--:|
| GAL12 Q24 | 9,823,365 | 39.837878 | .972343 | 99.279896 |
| GAL14 Q24 | 9,047,925 | 39.837878 | .972343 | 99.279896 |
| x265 slow CRF28 | 9,536,936 | 39.900797 | .975442 | 99.302645 |
| x265 slow CRF30 | 7,524,101 | 38.702755 | .969040 | 98.489425 |

Neither of the two measured x265 files is a strict match in quality:
CRF28 is larger but better on every score; CRF30 is smaller but worse on
every score. Interpolate log bytes separately between the two HEVC
measurements for each GAL14 target. These are three **different estimated
control operating points**, not actual files or a joint matched-quality
result. In particular, SSIM favors x265. The 4K VMAF values are near the
upper end of the scale. This is not a BD-rate measurement.

| Target | Interpolated HEVC bytes | GAL14 relative to estimate |
|:--|--:|--:|
| PSNR 39.837878 | 9,418,937 | −3.94% |
| SSIM .972343 | 8,502,998 | **+6.41%** |
| VMAF 99.279896 | 9,473,901 | −4.50% |

## Byte and quality checks

Repacking starts from the archived GAL12 output; no source video, model
file, extra codebook, or recovered GAL12 stream is needed by the GAL14
decoder. An independent framing pass checked the header, packet lengths,
range prefixes, all CRCs, filter positions and exact EOF:

| Cost | Bytes |
|:--|--:|
| Header with stream version and CRC | 16 |
| 104 picture packets including lengths and CRCs | 9,026,498 |
| 104 unchanged display-filter packets including lengths and CRCs | 21,411 |
| **Total** | **9,047,925** |

In a separate execution, `unpack` recovered the GAL12 bytes exactly
(`cmp` and SHA-256). Standalone `decode` produced 1,293,926,400 bytes
of I420 with the same SHA-256 as the previously scored GAL12 output.
The three quality values therefore reuse its measured scores, including
the `vmaf_4k_v0.6.1` model; there was no second metric computation.

```sh
./xcodec repack original-gal12.x gal14.x
./xcodec unpack gal14.x recovered.x
cmp original-gal12.x recovered.x
./xcodec decode gal14.x output.yuv
wc -c gal14.x output.yuv
sha256sum original-gal12.x recovered.x gal14.x output.yuv
```

| SHA-256 | Digest |
|:--|:--|
| Source I420 | `467d93f5dee7835995e4cb187fa08aa4eef907665f3f4aad1f5aa94cdcd4d4d1` |
| Original and recovered GAL12 | `a7ad57aaea1c7491898969ac9974928febad2e74a6768b594546e444d3adff9c` |
| GAL14 | `63632a9e376460728f2a7919d65f8f91efc6224d41c0d71c25c6274bb9ef5bef` |
| Decoded GAL14 and GAL12 I420 | `8c0739a708496b615f4d004e7fd0cce25ac2cef56a5e48054163f2fc4f9f2f6e` |

## Time and provenance

One pinned logical CPU on a shared Intel Xeon Platinum 8573C, nice 10,
768 MiB virtual address cap, GCC 14.2.0. Repack: 76.254 s. Inverse:
157.154 s. Standalone direct decode: 446.896 s. All are elapsed
seconds excluding setup guards, `cmp` and SHA-256 checks. The earlier
GAL11 encode (908.092 s) and GAL12 refinement (278.597 s) were **not**
rerun. Their sum plus this repack is 1,262.943 s, not a fresh end-to-end
time. Inverse is an optional verification step, not part of encoding or
ordinary playback. No real-time speed claim.

Source: GAL14 commit `a831568528d468ca7ddc7b3b06fdf4c38bfbe7a9`;
underlying GAL12 commit `9068095881c5c5e4c9d6747f5ba2124b9e85440a`.
For the reproducible numerical record see [native-repack.json](native-repack.json).
