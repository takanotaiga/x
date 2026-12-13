# Exact 256×144 center crop, eight unscaled frames

This is **one region of a previously seen demo**, not a full 4K result.
The input was the first eight frames of the sanitized 3840×2160, 30 fps
video. It preserves only the 256×144 center at x=1792, y=1008 without
resizing: 1/225 of each frame's area. All encoders start fresh on the
crop. This is a different experiment from scaling the entire frame to
256×144, from VTM random access and from the lossy AV2 hold-outs.

[Fixed plan](evidence/roi-exact-plan.json) · [Measurements](evidence/roi-exact-results.json)

| Mode | Role | Complete stream bytes | vs VTM | vs AV2 |
|---|---|---:|---:|---:|
| GAL7, encode-mix Q0 | Primary | 98,747 | −16.65% | −15.26% |
| VTM 24.0, low delay + lossless | Reference | 118,476 | | |
| AVM 1.0.0, AV2 CPU-used 9 lossless | Reference | 116,531 | | |
| GAL10, fixed encode-compact Q0 | Secondary | 97,956 | −17.32% | −15.94% |

Each independent decoder reproduced the same 442,368 bytes of 8-bit
I420, SHA-256 `eb558b2410e1f2cb004eb1a65326e1b8c4e1de94305bb4f3657c1058823f1a72`.
VTM's encoder reconstruction also matched. Each rate difference is
100 × (candidate bytes / reference bytes − 1). No rate interpolation,
auxiliary model, variant selection or quality score was used. The two
Gale modes were chosen before this run; the primary result is GAL7.

The [runner](roi_exact.py) pins each tool and VTM configuration by
SHA-256. It serializes the four profiles on CPU 4, with a four-second idle
check (≥90%), more than 6 GiB available memory, a 4 GiB per-process
address-space cap and 1,200 seconds per profile for encoding and decoding.
AVM uses two software threads pinned to the same CPU as the other modes.
No timeout, guard failure or retry occurred. Compression depends on the
scene and profile. This measurement says nothing about broad superiority,
general lossy compression, larger reference configurations or whole clips.

Offline verification of the archived numbers and plan requires no media:

```sh
python3 benchmarks/codec/roi_exact.py verify benchmarks/codec/evidence
python3 -m unittest discover -s benchmarks/codec -p test_roi_exact.py
```

For an exact local replication, the Linux host, pinned binaries and
configuration hashes must match. The plan records commands with symbolic
file roles. Use a new private scratch directory, never a source checkout.
`prepare` accepts only the hash-pinned video-only source, extracts the
fixed crop and records the input and script digests. Compare the generated
plan to the archived plan before `evaluate`, which refuses to run a second
time in that directory. Do not commit the work directory or tool logs.

```sh
set -eu
script=benchmarks/codec/roi_exact.py
work=$(mktemp -d)/study
set -- --gal7 "$gal7" --gal10 "$gal10" --bin-dir "$bin_dir" --cfg-dir "$vtm_cfg_dir"
python3 "$script" prepare "$work" --source "$clean_mp4" "$@"
cmp "$work/roi-exact-plan.json" benchmarks/codec/evidence/roi-exact-plan.json
python3 "$script" evaluate "$work" "$@"
python3 "$script" verify "$work"
```
