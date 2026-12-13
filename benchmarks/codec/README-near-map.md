# GAL8 transfer: where does the size advantage disappear?

**The 4K demo win is not a general near-lossless win.** Across all four
640×360 natural windows, every measurable B1/B2 mean-rate comparison
below favors the baseline. The two sources each supply adjacent windows;
they are not four independent clips.

On the [104-frame demo](evidence/near-gal8-4k-all.json), B1 was 41.17%
smaller than x265 slow CRF 0 (lossy) and 10.56% smaller than
[x264 veryslow CRF 1](evidence/near-extra-4k-all.json) at higher PSNR and
SSIM. These are **individual measured points**, not matched-quality curves.
The AVC outcome already reverses on the first eight frames of that demo.

## Rate changes within each row

GAL8 relative to the named control, % at matched **PSNR / SSIM** separately.
Positive means larger. A dash means no comparable interval or no test.
All cells use only the intersection of measured frontiers (mean log rate);
neither rows nor metrics are pooled.

| Input (8-bit I420) | AVC | HEVC | AV1 | VVC |
|---|---:|---:|---:|---:|
| Demo 3840×2160, 0–7 | +7.44 / +5.11 | −18.97 / −22.68 | – | – |
| Demo center 768×432, 0–8 | – | −2.91 / +2.34 | −26.08 / −20.80 | −10.74 / −5.78 |
| FourPeople 640×360, 0–11 | +0.92 / +13.63 | +13.31 / +18.13 | +3.71 / +9.12 | +19.23 / +19.24 |
| FourPeople 640×360, 12–23 | +7.24 / +15.78 | +12.72 / +13.99 | +7.69 / +11.57 | +26.36 / +25.52 |
| blue_sky 640×360, 0–11 | – | – / +15.80 | +22.72 / +47.09 | +14.56 / – |
| blue_sky 640×360, 12–23 | – | +15.83 / +15.86 | +25.98 / +42.95 | +13.20 / – |

Some blue_sky overlaps are tiny: HEVC SSIM 0.000005 and VVC PSNR
0.0303 dB in the first window. See the [full caveats](README-heldout-near.md).
The center VVC run used two threads versus one on Xiph. Source, duration,
cadence and crop also differ; this is not a controlled test of any one factor.

**Separate [AV2 micro-test](README-heldout-av2.md):** at 128×96, frames
9–13 only, FourPeople was +77.11 / +62.09 and blue_sky +176.71 / +94.41.
No other geometry was used for those comparisons. They cannot isolate
the cause of the larger deltas.

## Byte accounting and next experiment

GAL8 reconstructs selected reference frames (anchors) exactly, even in
bounded mode. On blue_sky, **anchor payloads alone** exceed the *entire*
libaom CRF 3 streams. The measured AV1 outputs score higher on both
aggregate metrics without interpolation, but have larger peak errors.

| blue_sky, 640×360 | GAL8 B2 bytes (anchors only) | AV1 bytes | PSNR: GAL8 / AV1 | SSIM: GAL8 / AV1 | Peak: GAL8 / AV1 |
|---|---:|---:|---:|---:|---:|
| 0–11 | 453,063 (323,002) | 294,816 | 49.694 / 50.176 | .991477 / .992898 | 2 / 8 |
| 12–23 | 493,691 (344,457) | 327,508 | 49.707 / 50.369 | .992113 / .993378 | 2 / 7 |

No sampled AV1 point on these windows meets the B2 maximum error. CRF/QP
does not promise such a bound; a measured peak is not a codec guarantee.
The demo controls did not record per-sample peaks. Do not infer them.

1. **Test bounded reconstructed anchors first.** With existing anchor
   payloads fixed, even free interior coding would not close these two
   AV1 aggregate-quality gaps. Verify the per-sample bound after independent
   decoding. Then optimize the anchor schedule jointly with residual cost.
2. **Do not prioritize shorter headers.** Across the four 640×360 windows,
   exact anchor payloads account for 53–68% at B1 and 70–81% at B2.
   Framing is 16 bytes per stream plus 8 per picture. Even adding the
   five bytes used to initialize each range decoder (already in payload)
   gives just 172 bytes per 12-frame stream, below 0.04% of B1/B2.
   Those five bytes carry coded information, not necessarily removable waste.

## Reproduce without encoding

From `benchmarks/codec/`, run `python3 near_frame_map.py`. It reads the
frozen JSON reports and [packet ledger](evidence/near-frame-ledger.json),
checks 18 GAL8 stream digests against report IDs, byte totals, schedules
and distortion-free anchors, and recomputes the comparisons. It does not
authenticate raw streams from JSON. To reproduce the ledger itself,
pass `--streams` followed by the corresponding 18 original B1/B2 file
paths. The reader checks header and packet CRCs and parses the first
two range-coded span bits of each reference picture after frame zero.
The ledger stores lengths in coding order and anchors in display order;
no source pixels or video payloads are published.
