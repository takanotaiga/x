# Decoded quality vs. elementary-stream bytes

The codec is C++ and does not link to any comparison software. The **benchmark
only** uses Python 3.11+ standard library, FFmpeg/ffprobe (tested on 7.1.6
with `libx265`, `libaom-av1`, HEVC/AV1 decoders and PSNR/SSIM filters) and,
optionally, [Netflix's VMAF CLI](https://github.com/Netflix/vmaf/releases).
Paths in the examples are relative to the repository root. Put output directories
**outside** the checkout. Each run retains raw input plus one bitstream per
point; 4K needs several GiB of scratch space.

```sh
python3 -m unittest discover -s benchmarks/codec -v
demo=/path/to/demo-video-only.mp4
vmaf=/path/to/vmaf
# Independent full-clip comparison. Each point is checkpointed in results.json.
python3 benchmarks/codec/rd.py "$demo" /tmp/gale-rd --xcodec ./xcodec \
  --profile slow --vmaf-bin "$vmaf"
python3 benchmarks/codec/compare.py /tmp/gale-rd/results.json
# Lossless is a separate experiment, requiring Q=0 support in the X binary.
python3 benchmarks/codec/rd.py "$demo" /tmp/gale-exact --xcodec ./xcodec \
  --profile slow --lossless
```

Use `--only hevc aom` to prepare reference streams before the candidate is
ready, then `--only x --xcodec ./xcodec` in the same run directory. Use the
same source, profile and VMAF options. One writer per run directory. A changed
candidate binary requires a fresh directory. `--aom 24,34,44 --hevc 20,28,36
--x 12,20,32,52` overrides the ladders; the numeric values have **different
meanings** across encoders. Tune the ladders to sample overlapping quality.
`--frames 8` and `--size 640x360` are strictly pilot settings, not evidence of
a full 4K result. `--frames` uses a prefix; `--size` applies Lanczos once before
the input is shared across codecs. Omitting `--vmaf-bin` reports PSNR and SSIM
only. `--lossless` overrides all ladders and omits lossy metrics.

## Protocol

- Use each decoded video frame exactly once, in coded raster orientation, with
  passthrough cadence. Reject irregular frame timestamps. Normalize **once**
  to unpadded 8-bit I420. The sanitized benchmark clip is 3840 × 2160,
  30 fps, 104 frames; the native raw sequence is 1,293,926,400 bytes, SHA-256
  `467d93f5dee7835995e4cb187fa08aa4eef907665f3f4aad1f5aa94cdcd4d4d1`.
  Its H.264 input is already lossy; "lossless" refers to these decoded planes.
- Feed identical bytes to all three encoders. Count the complete raw Annex B
  HEVC stream (optional encoder-version string disabled), low-overhead AV1 OBUs
  or native X bitstream. Headers are included. No audio, source container,
  metadata tracks, or network-retrieved models are included. No common output
  container or random-access requirement is imposed.
- `probe`: x265 fast / libaom CPU-used 7; `slow`: x265 slow / libaom 3;
  `thorough`: x265 veryslow / libaom 1. By default AV1 uses good-quality mode,
  CRF, zero target bitrate, row MT and 35-frame lookahead. HEVC uses CRF.
  Lossless uses `lossless=1` (x265), CRF 0 (libaom), Q 0 (X). Decode each
  bitstream separately. Require the expected raw byte count for quality tests,
  and the exact decoded SHA-256 of the source for every lossless point.
- Report [FFmpeg PSNR and SSIM](https://ffmpeg.org/ffmpeg-filters.html#psnr):
  average/all-component scores for the main comparisons and luma separately.
  For VMAF, report the arithmetic mean of all frames using the built-in
  `vmaf_4k_v0.6.1` at 3840 × 2160 or `vmaf_v0.6.1` otherwise. VMAF can
  saturate; inspect the other metrics as well. This is not a subjective test.
- Remove empirically dominated points for **each metric independently**. Use
  piecewise-linear interpolation of log bytes versus quality only inside
  the intersection shared by all three frontiers. The integral uses every
  knot of every curve. Negative `x_rate_delta_pct` means X is smaller on
  average **for this metric and interval**. It is not cubic BD-rate and not a
  blanket win. Also report measured rate brackets for simultaneous thresholds
  on all enabled metrics; brackets are not interpolated scores or proof of
  dominance. No common quality interval means no lossy rate claim.
- Report size at exact reconstruction separately. Do not infer superiority for
  lossy coding, other clips, other presets or the standards generally from a
  smaller lossless bitstream. Timings are informational, not acceptance criteria.

The X executable must accept `encode INPUT.yuv OUTPUT.x W H FRAMES Q` and
`decode INPUT.x OUTPUT.yuv`. It may not receive the source at decode time or
use an external per-clip dictionary. Include any such information in the stream.


## Independent runs and offline checks

To reuse reference encodes across experiments, run the first command above
with `--only hevc aom` in one directory. Run it again with `--only x` and
`--xcodec` in a second directory. Use identical options for the source,
profile, scoring and lossless mode. For example:

```sh
python3 benchmarks/codec/combine.py /tmp/refs /tmp/candidate > /tmp/comparison.json
python3 benchmarks/codec/combine.py /tmp/comparison.json
```

Directory arguments verify lengths and hashes of the raw source and every
bitstream. A JSON file alone checks internal consistency and recomputes the
comparison from its records; it cannot establish that the recorded encodes
or scores are genuine. The tool rejects duplicate points, mismatched settings,
mixed X executables and exact decodes whose hash differs from the source.

## GAL6 bounded-error tests

These are **lossy** tests. With `--near`, X uses
`encode-near INPUT.yuv OUTPUT.x W H FRAMES B`. The `--x` values are now
bounds B = 1…16 (default 1,2), not ordinary quantizers. A B=1 file must
reconstruct every Y, U **and** V sample within one integer value. The runner
checks the advertised geometry and bound, audits every sample, and checks
integer SSE against FFmpeg's all-channel PSNR. The optional second command
below independently decodes and emits per-plane statistics.

Use a [GAL6-capable revision](https://github.com/takanotaiga/x/commit/8aa2999064838fe07f86a27fabeb9cbe5a938e9f)
and the same video-only remux. `--single-thread` sets x265 to `pools=none`,
one frame thread, libaom to one thread and VMAF to one thread. Keep this flag
on all partial runs. Single-thread runs use the same preset names as the
default mode but are recorded with distinct settings.

```sh
# Native first eight frames. This is not a full-sequence result.
python3 benchmarks/codec/rd.py "$demo" /tmp/near8 --xcodec ./xcodec \
  --near --frames 8 --single-thread --profile slow --vmaf-bin "$vmaf" \
  --x 1,2 --hevc 0,2,5 --aom 1
python3 benchmarks/codec/near_audit.py ./xcodec /tmp/near8/ref.yuv /tmp/near8/x-1.x
# Nine-frame 768x432 center crop, without scaling.
python3 benchmarks/codec/rd.py "$demo" /tmp/near9 --xcodec ./xcodec \
  --near --frames 9 --crop 768:432:1536:864 --single-thread --profile slow \
  --vmaf-bin "$vmaf" --x 1,2 --hevc 0,2,5,9,13,17 --aom 1,5,10,15,20
```

`--hevc 0` here explicitly sets CRF 0 **without** `lossless=1`; it is not
the lossless control. AV1 CRF 0 remains reserved for `--lossless`. A small
number of ultra-high-quality points may give no common quality interval.
Report the actual measured bytes and scores rather than extrapolating.
A saturated VMAF score alone cannot establish equality. A wholly lossless
decode has infinite PSNR and is not a finite point on these lossy ladders.

## Explicit mixed-probability profiles

With a supporting codec, add `--mix` to the above commands in a **fresh**
directory. This does not change the reference settings:

- `--lossless --mix` calls `encode-mix` with Q=0 and checks GAL7 headers.
- `--near --mix` calls `encode-near-mix` with B=1…16 and checks GAL8 headers.
  To attribute a size change solely to entropy coding, verify identical
  decoded SHA-256 values at each tested bound against GAL6. Matching an
  error bound alone is not sufficient.

The runner rejects `--mix` without either mode and stores the X command and
required bitstream version as `config.x_mode` and `config.x_version`. Run
`near_audit.py` on either GAL6 or GAL8; it rejects other profiles.

## Other FFmpeg controls

`extra.py` reuses the source extraction and metrics from `rd.py`. It writes
`extra.json` in a separate directory, including version strings, flags, packet
sizes, file hashes and decoded hashes. It does **not** mix extra controls into
the original three-codec comparison. The default exact run requires libx264,
libvpx-vp9 and FFV1. `--frames 8` limits the command to the prefix; omit it
to measure all 104 frames.

```sh
python3 benchmarks/codec/extra.py "$demo" /tmp/other-exact --frames 8 --lossless
python3 benchmarks/codec/extra.py "$demo" /tmp/other-near --frames 8 \
  --codecs x264 vp9 --x264 1,3,5 --vp9 1,4,8 --vmaf-bin "$vmaf"
```

Each encoder runs one at a time, using one thread. The exact results use
x264 veryslow QP 0, libvpx-vp9 good CPU-used 1 with `-lossless 1`, and FFV1
version 3 with a custom range table and context model 1. A failed full raw
SHA-256 match aborts the run. For lossy tests use positive CRFs for H.264
and VP9; FFV1 is lossless only. The settings are recorded per point.

The comparison uses `bytes`, not the larger `file_bytes`:

- H.264: the full Annex B stream including SPS/PPS, excluding optional SEI.
- VP9: all IVF packet payloads. The 32-byte file header and 12-byte headers
  per packet belong to IVF and are excluded.
- FFV1: all Matroska video packet payloads plus the required
  [configuration record](https://www.rfc-editor.org/rfc/rfc9043.html#section-4.2).
  Container identifiers can change even when compressed sizes are identical.

These files remain in the local run directory. Report only metrics derived
from an identical source, raster, frame count and sampling cadence.

## Combining exact controls

`exact_table.py` accepts separately measured exact reports on the same source.
It rejects incomplete control sets, different input sampling or any decoded
hash mismatch. Supply the linked library versions **used for that run**. The
example below reproduces the archived first-eight comparison; add
`--av2 /path/to/external.json` only if a verified AV2 measurement exists on
the exact same decoded planes.

```sh
e=benchmarks/codec/evidence
python3 benchmarks/codec/exact_table.py \
  --reference "$e/lossless-gal2-4k-first8-thorough.json" \
  --extra "$e/extra-exact-4k-first8.json" \
  --candidate GAL2 "$e/lossless-gal2-4k-first8-thorough.json" \
  --candidate GAL7 "$e/lossless-gal7-4k-first8.json" \
  --hevc-version 4.1+1-1d117be --aom-version v3.12.1
```

## External reference CLIs: VVC and AV2

`external.py` uses independent encoders and decoders, not libraries linked
into the candidate. It stores the exact CLI argument lists with path placeholders,
executable hashes, coded and decoded hashes, and measurements in
`external.json`. Provide the executable directory in `$bin`. AV2 uses the
[AOMedia reference model](https://av2.aomedia.org/), version 1.0.0, not
libaom's AV1 encoder. VVC uses [Fraunhofer VVenC](https://github.com/fraunhoferhhi/vvenc)
1.14.0 with explicitly 8-bit input and internal precision. The command here
decodes with FFmpeg's VVC decoder; `--decoder reference` uses VVdeC.

```sh
# Small AV2 pilot: also use --size 256x144 --frames 8 for rd.py and extra.py.
python3 benchmarks/codec/external.py "$demo" /tmp/av2-pilot --bin-dir "$bin" \
  --codec av2 --size 256x144 --frames 8 --cpu-used 9 --threads 2 --lossless
# VVenC QP 0 is lossy. Compare against the nine-frame unscaled center crop only.
python3 benchmarks/codec/external.py "$demo" /tmp/vvc-pilot --bin-dir "$bin" \
  --codec vvc --decoder ffmpeg --preset medium --threads 2 \
  --frames 9 --crop 768:432:1536:864 --q 0,5,6,7,8,9,10,11,12 --vmaf-bin "$vmaf"
```

The AV2 run counts the complete OBU stream. It accepts lossless output only
if every decoded byte matches the same raw reference. The VVenC run counts
the entire raw VVC bitstream and refuses an unexpected pixel format; it does
not silently convert a 10-bit output to 8-bit. A VVenC QP measurement is
not an assessment of the exact lossless tools in the VVC specification.
Both commands are pilots, not full 4K sequence results.

## Explicit GAL9 lossy mode

With a supporting codec, use `--partition` to dispatch `encode-rd` and
require a GAL9 header with the requested dimensions, frame count and
quantizer. This is a separate lossy run and cannot be combined with
`--near`, `--lossless` or `--mix`. The original unflagged ladder still uses
`encode`. To repeat the exploratory first-eight **fast** control ladder:

```sh
python3 benchmarks/codec/rd.py "$demo" /tmp/gal9-probe --xcodec ./xcodec \
  --partition --frames 8 --profile probe --hevc 20,28,36 --aom 26,34,42 \
  --x 20,24,32 --vmaf-bin "$vmaf"
```

Do not promote a result on these fast presets to a slow-preset comparison.

Use `external_compare.py` to compare a finite-quality external run with a
candidate measured on exactly the same raw input and with the same metrics.
The comparison rejects mismatched source metadata and VMAF builds. It
reports measured point pairs separately from metric-specific log-rate
averages, never extrapolating to untested quality.

```sh
python3 benchmarks/codec/external_compare.py \
  benchmarks/codec/evidence/near-gal8-center-9.json \
  benchmarks/codec/evidence/external-vvc-center-9.json
```

### Resource-constrained AV1 controls

`rd.py --single-thread --aom-lag 16` uses one libaom thread and 16 frames
of lookahead, not the default three threads and 35 frames. The lag override
is explicit in the run configuration; never merge such a run with the default
reference settings. The native 104-frame lossless control uses the original
35-frame setting.

## Compact exact profile

`--lossless --compact` explicitly selects GAL10 (`encode-compact`) and
verifies its header and decoded SHA-256. Do not combine it with `--mix` or
a lossy mode. The small AV2/VTM pilot uses `--frames 8 --size 256x144`, not
a native crop. GAL10 was tuned on this pilot; its small advantage there
is not an independent validation or an estimate for the full clip.

```sh
python3 benchmarks/codec/rd.py "$demo" /tmp/compact-pilot --xcodec ./xcodec \
  --only x --lossless --compact --frames 8 --size 256x144 --profile thorough
```

### Whole-stream exact search and VVC controls

Use `--lossless --best` instead of `--lossless --compact` for whole-stream
mode selection. The benchmark calls `encode-best` and records the bitstream's
actual `selected_version` on the measured point. It rejects non-lossless
versions, a mismatched header or a decoded hash that differs from the source.
This search costs multiple full encodes; it is not a new decoder profile.

The 256×144 pilot includes two VTM 24.0 lossless configurations. Keep them
separate: pass the low-delay report to `exact_table.py --vtm` and the
random-access report to `--vtm-ra`. With these controls, the initial GAL10
bitstream loses to random access by 21 bytes. The later `encode-best` search
selects a different GAL10 predictor and beats random access by 1,051 bytes.
Both modes were developed on this pilot. This is not evidence for general
superiority over VVC or AV2.

### A measured point versus separately configured controls

Use `target.py` instead of `combine.py` for one measured lossy X point and
controls that used different encoder settings. Each encoder's settings are
kept separate. Source, interval, pixel normalization and VMAF build must be
identical. The checker will not splice multiple profiles for one encoder,
or extrapolate a score outside a measured frontier.

```sh
python3 benchmarks/codec/rd.py "$demo" /tmp/gal9-104 --only x --partition \
  --xcodec ./xcodec --x 24 --profile slow --single-thread --vmaf-bin "$vmaf"
python3 benchmarks/codec/rd.py "$demo" /tmp/hevc-104 --only hevc \
  --hevc 28 --profile slow --vmaf-bin "$vmaf"
python3 benchmarks/codec/rd.py "$demo" /tmp/aom-104 --only aom \
  --aom 34 --profile slow --single-thread --aom-lag 16 --vmaf-bin "$vmaf"
python3 benchmarks/codec/target.py /tmp/gal9-104 /tmp/hevc-104 /tmp/aom-104
```

An exact score match uses measured bytes. A bracketed score uses piecewise
linear interpolation in log bytes on the control frontier; each metric may
give a different answer. An unbracketed target has no estimated rate. A
dominance label, in contrast, always compares two *measured* operating points.
It requires no more bytes and no worse aggregate PSNR, SSIM or enabled VMAF,
with at least one strict improvement. A single point does not establish an
interval-wide rate advantage.

## Explicit GAL11 lossy mode

For a GAL11 encoder, replace `--partition` with `--super` to require
`encode-super`. The benchmark checks the GAL11 header version, geometry,
frame count and Q before measuring the decoded bytes. It will not accept
another lossy profile, a bounded-error stream or a lossless stream in its
place. Reproduce the native first-eight exploratory operating point with:

```sh
python3 benchmarks/codec/rd.py "$demo" /tmp/gal11-probe --xcodec ./xcodec \
  --super --frames 8 --profile probe --hevc 20,28,36 --aom 26,34,42 \
  --x 24 --vmaf-bin "$vmaf"
python3 benchmarks/codec/target.py /tmp/gal11-probe
```

This tests one measured GAL11 point against the **fast** control ladders,
not a shared quality interval or a slower reference profile.

## Two-stage GAL12 refinement

For a binary supporting `refine`, use a verified GAL11 run as the base. A
GAL11 base encoder and a compatible GAL12 refiner can be different binaries.
The new output directory must be on the same filesystem as the base. Both
directories share an immutable `ref.yuv` hard link; do not edit it.

```sh
python3 benchmarks/codec/refine.py /tmp/gal11-probe /tmp/gal12-probe \
  --xcodec ./xcodec-gal12 --vmaf-bin "$vmaf"
python3 benchmarks/codec/combine.py /tmp/gal12-probe
```

The tool verifies the base report, input interval, raw digest, encoded bytes,
GAL11 header and metric settings. Only the refinement encoder gets access to
the original raw input. Each decoder receives a standalone GAL12 stream; all
of its bytes, including the embedded base packets, are counted once. Results
record the two executable hashes and base bitstream digest, as well as base,
refinement and total encoding time. The output report contains X points
only. To compare them to the same control ladder, give `target.py` the
GAL12 run and a matching **control-only** run. Do not include a second X
version in the same comparison.
