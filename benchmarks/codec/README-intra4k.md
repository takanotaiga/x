# Exact first-picture probe at 3840×2160

This is **one standalone I picture**, frame index 0 of the same previously
seen video-only demo. It uses the entire raster without resizing or cropping.
It does not measure inter-frame compression, other frames, whole-sequence
memory use, different presets or other sources.

[Fixed plan](evidence/intra4k-plan.json) ·
[Measurements](evidence/intra4k-results.json) ·
[Runner](intra4k.py)

GAL7 used **18.34% fewer bytes** for this picture. Sizes include all
headers in each complete, standalone bitstream. The percentage formula
is 100 × (GAL7 bytes / VTM bytes − 1).

| Exact mode | Bytes | Encode (s) | Decode (s) | Encode peak RSS (KiB) | Decode peak RSS (KiB) |
|---|---:|---:|---:|---:|---:|
| GAL7, encode-mix Q0 | 3,340,077 | 2.464 | 1.962 | 42,992 | 29,748 |
| JVET VTM 24.0, low-delay + lossless, temporal filter off | 4,090,026 | 432.640 | 7.103 | 1,322,644 | 1,023,748 |

The GAL7 header specifies one frame and Q0. Both VTM programs reported
one I picture at POC 0. The VTM encoder reconstruction and both independent
decoder outputs each matched the original 12,441,600 bytes of 8-bit I420,
including SHA-256
`0714b790ba15e1a55564f12de8cb97c60a7bbfb7f4306120ce89d206c8fd49e2`.

### Feasibility and limits

The run finished in 505.576 seconds, including extraction and guard waits,
with no timeout or retry. Each process ran on logical CPU 4. Before each
of the five commands, the runner required ≥90% idle over 12 seconds and
>6 GiB of available memory. The 4 GiB per-process address-space cap is
not a measured RAM requirement. Each listed peak is that child's Linux
`wait4` `ru_maxrss` (KiB), not a sum or an estimate for a video. Times are
wall seconds on a shared host, not controlled throughput measurements.

One 3,600-second budget covers extraction and all stages. Child execution
stops at 3,540 seconds from the common monotonic origin. The launch also
uses a hard process-group watchdog. Any failure or timeout stops the
study without a retry or rate comparison.

### Verification

Offline checks use only Python, the frozen script and the two JSON records:

```sh
python3 benchmarks/codec/intra4k.py verify benchmarks/codec/evidence
python3 -m unittest discover -s benchmarks/codec -p test_intra4k.py
```

A separate Linux replication requires the hash-pinned cleaned video, tools
and VTM configurations in the plan. The runner freezes the raw digest,
command vectors and binary hashes before launching either codec. Use the
watchdog and a new private directory outside the checkout. Do not commit
frames, streams, logs or local paths.

```sh
set -eu
umask 077
script=benchmarks/codec/intra4k.py
work=$(mktemp -d)/study
timeout --signal=KILL 3600s python3 -B "$script" run "$work" \
  --source "$clean_mp4" --gal7 "$gal7" --bin-dir "$bin_dir" --cfg-dir "$vtm_cfg_dir"
cmp "$work/intra4k-plan.json" benchmarks/codec/evidence/intra4k-plan.json
python3 -B "$script" verify "$work"
```
