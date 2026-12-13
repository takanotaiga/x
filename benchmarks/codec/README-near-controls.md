## High-fidelity controls: first eight native frames only

All encoders consume the same 3840×2160 I420 bytes from the video-only
remux. Decode and compare all eight frames. GAL8 uses a per-sample
error bound (1 or 2); the other rows use CRF. None of those scales
is a quality metric. x265 CRF 0 is **not** the separate x265
`lossless=1` control.

| GAL8 vs. | Shared PSNR interval (dB) | Mean rate change | Shared SSIM interval | Mean rate change |
|---|---:|---:|---:|---:|
| x265 slow | 53.7884–56.8094 | −18.97% | .998535–.999085 | −22.68% |
| x264 veryslow | 53.7884–55.1059 | +7.44% | .998535–.998835 | +5.11% |
| libvpx VP9 good cpu1 | 53.7884–56.8507 | −23.91% | .998535–.999032 | −31.37% |
| libaom AV1 cpu3 | No interval | — | No interval | — |

Negative means fewer bytes. Each entry integrates linear interpolation
of the logarithm of size against one quality metric on that pair's
shared frontier, not cubic BD-rate. These are sparse pilot estimates,
not simultaneously matched measurements. AVC required fewer bytes over
the shared intervals. The AV1 CRF 1 point had lower measured PSNR and
SSIM than either GAL8 point, so there is no matched AV1 interval.
4K VMAF was saturated at 100 on both GAL8 points; it cannot produce
a positive-width shared interval either. No ranking is implied on
other content, longer runs or ordinary bit rates.

x264 uses Annex B, retaining all SPS/PPS and coded slices while omitting
SEI. VP9 counts packet bytes, not the IVF wrapper (32 bytes plus 12 per
packet). The record contains both VP9 sizes. Timings on the shared CPU
are not a throughput comparison.

```sh
python3 benchmarks/codec/extra.py "$demo" "$work/controls" \
  --frames 8 --codecs x264 vp9 --x264 1,3,5 --vp9 1,4,8 --vmaf-bin "$vmaf"
python3 benchmarks/codec/pairwise_near.py \
  benchmarks/codec/evidence/near-gal8-4k-first8.json "$work/controls/extra.json"
```
