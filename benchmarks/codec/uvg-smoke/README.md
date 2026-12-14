# uvg266 lossless compatibility check: no qualifying stream

The tested **uvg266 0.8.1 / FFmpeg 7.1.6 pairing did not qualify** as
an independent lossless comparator. The encoder exited successfully with
`--lossless`, but FFmpeg’s native VVC decoder stopped on the first picture
with “Invalid data found when processing input” (exit 183). It emitted zero
bytes. FFprobe returned success yet reported decode errors and no pictures.
It uses the same decoder library and is not a second independent decoder.

This identifies a compatibility failure under these exact settings. It
does not isolate an encoder or decoder bug, establish nonconformance, or
rule out other builds. There is **no compression result**. No demo
footage, second preset, full GOP or larger test was used. This synthetic
probe is separate from any VTM result.

A [second decoder check](README-vvdec.md) found that VVdeC 3.3.0 also
rejected the identical stream and produced zero frames. Neither check
can establish the cause.

## Fixed input and acceptance rule

Three original 192×128 8-bit I420 pictures at 30 fps (110,592 bytes),
with motion and varying chroma. The [runner](uvg_smoke.py) generates the
planes without reading any video. One encode: medium preset followed by
low-delay `lp-g4d3t1`, period zero, lossless, threads and frame overlap zero,
WPP disabled. No PSNR, encoder-info SEI or decoded-picture hash SEI. See
the [record](uvg_smoke_result.json) for both command lines, per-picture
input hashes and stream identity.

The gate requires error-free independent decoding, three yuv420p pictures
at the original dimensions and byte equality to the entire ordered input.
No pixel-format conversion, scaling or frame duplication is allowed.
The empty-output digest in the record is the SHA-256 of zero bytes, **not**
a successful picture hash. Process wall times are diagnostics only.

## Header observations

The encoder described I, B, B with prior pictures on both reference lists.
FFmpeg’s separate `trace_headers` stream-copy pass parsed POC LSB 0, 1, 2;
the two later pictures signaled inter allowed and slice type 0. At POC 1
both lists had one entry; at POC 2 they had two each and the active-count
override signaled two per list. Header parsing is not a decode, evidence
of reconstructed reference availability or proof of prediction by any
particular block. No VTM or VVdeC result is implied.

## Reproduction

A clean [upstream revision](https://github.com/ultravideo/uvg266/tree/d008a00335bf8874109b031d53606e6dd9cb88e4)
is required. The [build script](build_uvg_smoke.sh) uses GCC 14.2.0 with
Haswell instructions on Linux x86-64 and selects the sources in the
[upstream build](https://github.com/ultravideo/uvg266/blob/d008a00335bf8874109b031d53606e6dd9cb88e4/CMakeLists.txt#L101-L116),
including the upstream exclusion of an unfinished AVX2 file. It generates
the version header using the commit date. This is a direct GCC build, not
an upstream prebuilt package. FFmpeg and FFprobe were Debian
`7.1.6-0+deb13u1`. The [frozen hashes](uvg_smoke.freeze) cover the two
scripts. Shared library SHA-256 pins:

| Library | SHA-256 |
|---|---|
| libavcodec.so.61 | `803ea982000b1a105ff853d2718a82e154e7b8624fe647da743fd2b922b8f7c7` |
| libavformat.so.61 | `b07be591d2aab871a0c2d35ecc209f537e7e0efa9c12a3a993711e802527cf08` |
| libavutil.so.59 | `f68557ea26affa7f3a974feccefdf84c097aed8b695f132a6acb8cabc35077a2` |

From this directory, choose one idle CPU. Use a fresh private scratch
directory outside the checkout; keep logs, binaries and media there.

```sh
set -eu
umask 077
ulimit -v 4194304
cpu=4
work=$(mktemp -d)
sha256sum -c uvg_smoke.freeze
git clone --depth 1 --branch v0.8.1 https://github.com/ultravideo/uvg266.git "$work/src"
taskset -c "$cpu" sh build_uvg_smoke.sh "$work/src" "$work/out"
status=0
taskset -c "$cpu" python3 -B uvg_smoke.py "$work/out/uvg266" "$work/one" || status=$?
printf 'verification exit: %s\n' "$status"
cat "$work/one/result.json"
```

Exit 1 with `exact: false` is the recorded rejection. The fixed gate does
not require repeating it. If checking a new build, compare the actual hashes
and decoder diagnostics instead of assuming the same outcome.
