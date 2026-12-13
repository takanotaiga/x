# Reversible entropy pass: fixed reconstruction and full-stream costs

**Scope.** Q24 ordinary lossy video. This compares each packed file with
its own GAL11 or GAL12 input. It does not make a lossless-original claim.
The implementation was developed on a strip, then kept fixed for two
other clips. Both additional clips appeared in earlier project experiments;
they are holdouts for this model, not a blinded corpus. No source images
or video packets are distributed here.

## End-to-end results

All counts are file lengths in bytes. They include the header, all packet
framing and CRCs, the complete entropy payload and, for GAL14, every display
filter packet. No model sidecar. For all six rows, `cmp` passed both on
the original versus unpacked streams and on the two standalone decoded I420
videos. Scores are FFmpeg PSNR average (dB) and SSIM All, not just luma.

| Input | Profiles | Before | Packed | Change | PSNR | SSIM |
|:--|:--|--:|--:|--:|--:|--:|
| Strip | 11→13 | 326103 | 306254 | -6.09% | 40.453911 | .972672 |
| Strip | 12→14 | 331659 | 311810 | -5.98% | 40.591998 | .973362 |
| FourPeople | 11→13 | 72738 | 67081 | -7.78% | 40.752656 | .967446 |
| FourPeople | 12→14 | 75231 | 69574 | -7.52% | 40.817062 | .967644 |
| BlueSky | 11→13 | 258354 | 238521 | -7.68% | 40.914113 | .972250 |
| BlueSky | 12→14 | 262268 | 242435 | -7.56% | 41.071777 | .972539 |

The equal byte savings within each pair are expected: GAL14 leaves all
display weights intact, so only the underlying GAL11 image packets shrink.

## HEVC control and limitations

One x265 slow ladder per input. These are independently encoded points,
not a comparison at equal quantizer numbers. HEVC elementary streams
include their headers. FFmpeg 7.1.6, single-thread x265
`pools=none:frame-threads=1:log-level=error:info=0`, via
`benchmarks/codec/rd.py` (`encode_command`, `measure`).

| Input | CRF | Bytes | PSNR | SSIM |
|:--|--:|--:|--:|--:|
| Strip | 26 | 404684 | 41.633596 | .980531 |
| Strip | 28 | 313675 | 40.508825 | .975702 |
| Strip | 30 | 242649 | 39.378525 | .969672 |
| FourPeople | 26 | 62302 | 41.142947 | .969668 |
| FourPeople | 28 | 50242 | 40.164908 | .965384 |
| FourPeople | 30 | 40369 | 39.132895 | .959985 |

For each score independently, interpolate **log byte length** linearly
between its two bracketing x265 observations. Report
`100 × (packed_bytes / estimated_x265_bytes − 1)`. A positive number means
the packed file costs more. No extrapolation and no BD-rate estimate.

| Input | Packed | x265 B at PSNR | Change | x265 B at SSIM | Change |
|:--|:--|--:|--:|--:|--:|
| Strip | GAL13 | 309786.70 | −1.14% | 275709.57 | +11.08% |
| Strip | GAL14 | 319639.96 | −2.45% | 283929.62 | +9.82% |
| FourPeople | GAL13 | 57176.33 | +17.32% | 55723.66 | +20.38% |
| FourPeople | GAL14 | 57992.15 | +19.97% | 56280.51 | +23.62% |

The strip GAL14 file is smaller and has higher PSNR than the actual CRF28
file, **but lower SSIM**. On FourPeople, CRF26 is smaller and better on
both scores. The strip PSNR crossover is not a general x265 win, and this
subset does not establish any advantage against AV1 or newer codecs.
No x265 control was run for BlueSky in this experiment.

## Reproduction

- Strip: first 33 frames of the private 3840×2160 I420 benchmark, all
  columns, luma rows [928, 1232) with matching 4:2:0 chroma (3840×304,
  30 fps). This is a crop, not a resize or full-clip score.
- FourPeople: first 24 frames, 1280×720 at 60 fps.
- BlueSky: first 24 frames, 1920×1080 (raw I420, scored frame-for-frame).
- Source I420 SHA-256, respectively:

```text
49aa6c8367663b84c31b596e2d91fcc1af99e45867c5d2e2a1523abe45cf2097
4730e95233db8be382b77cf280a5022db3e0a10bd880f60383bd8e4a19023a24
f58f206c00b2c2d69d7b7d39cb283054078bef65a57e19dee3db85fc3db78404
```

From `codec/`, set `raw`, `w`, `h`, `frames` as above; `raw` is a planar
8-bit I420 input without row padding. Frame rate is external playback
metadata. All paths below should be distinct.

```sh
g++ -std=c++20 -O3 -march=native -ffp-contract=off -Wall -Wextra -Wpedantic xcodec.cpp -o xcodec
./xcodec encode-super "$raw" base.x "$w" "$h" "$frames" 24
./xcodec refine base.x filtered.x "$raw"
for input in base filtered; do
  ./xcodec repack "$input.x" "$input-packed.x"
  ./xcodec unpack "$input-packed.x" restored.x
  cmp "$input.x" restored.x
  ./xcodec decode "$input.x" before.yuv
  ./xcodec decode "$input-packed.x" after.yuv
  cmp before.yuv after.yuv
  wc -c "$input.x" "$input-packed.x"
  sha256sum "$input.x" "$input-packed.x" after.yuv
done
```

Single runs on a shared Intel Xeon Platinum 8573C, Debian GCC 14.2.
Wall seconds below are incremental packing, inverse and standalone
packed-to-raw times. They exclude the initial encode-super and optional
refine costs; neither stage is redone by the entropy tool. These are
not throughput guarantees.

| Input and original profile | Repack | Unpack | Packed decode |
|:--|--:|--:|--:|
| Strip 11 | 1.710 | 2.875 | 1.769 |
| Strip 12 | 1.603 | 1.788 | 8.099 |
| FourPeople 11 | 0.728 | 1.173 | 1.162 |
| FourPeople 12 | 0.693 | 0.698 | 4.206 |
| BlueSky 11 | 1.836 | 1.801 | 2.277 |
| BlueSky 12 | 1.918 | 1.900 | 9.915 |

The packed CLI tests include partial tiles, short and long GOPs, extreme
quantizers, frame order, noncanonical range tails, invalid lengths, oversized
dimensions, truncation, overflowed frame counts, header and packet CRCs,
and input/output aliases. Synthetic tests passed natively and also with
`-DXCODEC_PORTABLE -O2 -fno-tree-vectorize` and a separate portable
`-O1 -g0 -fsanitize=address,undefined -fno-sanitize-recover=all -no-pie`
build (leak detection disabled). The scalar binary additionally unpacked
and decoded the native-build strip GAL13 and FourPeople GAL14 streams
with byte-identical results.

### SHA-256 identifiers

C++ source: `6c777a5a6f3b9c1c51b2b1c71cde59cb41df928fdaa3975b82c294ee71e4e0f4`.
For each row in order: original stream, packed stream, standalone decoded
I420. Original and packed streams have the same decoded SHA-256.

```text
Strip 11
3f8e695b37df9e2da4bb813d52b82740061d38b4ba29624c5f10df4bb808e722
29b351d4669201c3421d8872ed8dab1405147caafecb7718b4159919caecba2d
a8773e500ebb06263c8bf964b87bde4fdf6ea45a6651f0adc15dd3a4568795b6

Strip 12
e89e6bba21bef7abe192b04c8e9a89cdfe43bed3c5b22f0be19fbfe3b49127ed
c42e8b377351dfad07fc758b1b6de831978871bd7301d08e96dc6fa1b8fdc100
7c0ff8d6fce593f91b451dbb1ba4e621ae9ce3dcb52c86870d62aed91cf6c5d7

FourPeople 11
e038fd6b6a6fc152fc930b3cdafb853652de587401db953c5d75c869ca79d4a9
8e0cd924ab4411aa713ee1e075d2fb4a9dedba4824a134a2ed66ca2fa4612192
c9df603249c3880d548a4606dafbdad12692d4ce482f955fb65dab872c1d76f6

FourPeople 12
b4cac270c51e60349c47aa0a469b4e8b282554e201112773671d0dd1f48b4727
2bf1b7d2764107dd15884e3c1fb27aeb81e62f3778ae37ac9427d57ccda0e688
a0a44b1175d2d57ec944c6eae7cb3821bb577a8a220bc327e319e20fa4ba319c

BlueSky 11
fa1e0e3165dba813de6aa3fffe152a0e45464f058413b8803e93ca953a428640
fe9d36ee06bc9bcf29bb5183fcf8349f880aa1943c6e77f316eea536cbf9b37b
f02d53fa3a73f863e38d7e8a39fba180763ef44c05fa213546f64af58513c88a

BlueSky 12
cdea15d4439786d43513e0a523776f97cfb1a82f911a7871e7dd89993cbb56a5
e1f8a976e8d09eed211dfc1580e7f0acee8793988b6b3523c994e54154c6e22d
a5dac76e80ca147fbc8df9abd674fe9fca9b86de4c4b147d7f601458d2cc7248
```
