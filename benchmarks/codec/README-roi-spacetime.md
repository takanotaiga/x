# Second exact ROI: unscaled 512×288, frames 48–55

For this check we chose one **different region and time in the same previously
seen demo** before running the encoders. It is not a new source. The eight
frames are zero-based indices 48 through 55 at 30 fps, cropped to 512×288 at
x=832, y=576 without resizing. The region covers 4/225 of each 3840×2160
frame (about 1.78%). No encoder has access to adjacent pixels or earlier
frames. Results cannot establish whole-frame, full-sequence, random-access
or lossy performance.

[Fixed plan](evidence/roi-spacetime-plan.json) ·
[Measurements](evidence/roi-spacetime-results.json) ·
[Initial 256×144 ROI](README-roi-exact.md)

| Mode | Role | Complete stream bytes | vs VTM | vs AV2 |
|---|---|---:|---:|---:|
| GAL7, encode-mix Q0 | Primary | 420,690 | −23.68% | −15.92% |
| VTM 24.0, low delay + lossless | Reference | 551,204 | | |
| AVM 1.0.0, AV2 CPU-used 9 lossless | Reference | 500,373 | | |
| GAL10, fixed encode-compact Q0 | Secondary | 437,995 | −20.54% | −12.47% |

All four independent decodes and the VTM reconstruction matched the
reference SHA-256 `61a5a6a2129e2925a5ccb43d9f6029734145191557f8e8cf10d1ce4aad39cd67`.
No guard failed and no run timed out. GAL7 used 17,305 fewer bytes than
GAL10 here; their ordering reversed relative to the initial crop.

We count the entire standalone stream, including headers. Each percentage
is 100 × (candidate bytes / reference bytes − 1); negative means smaller.
The pinned GAL7 primary and GAL10 secondary modes were specified in
advance rather than selecting the smallest result afterward. Other than
geometry, all encoder arguments, binary hashes and VTM configurations
match the initial study. The AV2 encoder uses two software threads on
the same single logical CPU. These are measurements of those exact
settings, not optimal rates for either standard.

### Verification

The [runner](roi_spacetime.py) shares the [pinned helper](roi_exact.py)
with the initial study. Before extraction and before each serial mode
it requires CPU 4 to have been ≥90% idle over 12 seconds and more than
6 GiB of available RAM. The runner and each child inherit a 4 GiB address
space cap. Each mode is limited to 1,200 seconds for encoding and decoding
together; any error or timeout ends the study with no retry. Only an
independently decoded byte-for-byte match of all 1,769,472 bytes of
8-bit I420 counts. VTM's encoder reconstruction must also match.

Offline checks (no media or external codec binaries required):

```sh
python3 benchmarks/codec/roi_spacetime.py verify benchmarks/codec/evidence
python3 -m unittest discover -s benchmarks/codec -p test_roi_spacetime.py
```

The following Linux replication requires the clean video-only source,
pinned tools/configurations, and a new private directory outside the
checkout. Check the regenerated plan (including the raw digest) before
encoding. Never add the work directory or logs to the repository.

```sh
set -eu
umask 077
script=benchmarks/codec/roi_spacetime.py
work=$(mktemp -d)/study
set -- --gal7 "$gal7" --gal10 "$gal10" --bin-dir "$bin_dir" --cfg-dir "$vtm_cfg_dir"
python3 "$script" prepare "$work" --source "$clean_mp4" "$@"
cmp "$work/roi-spacetime-plan.json" benchmarks/codec/evidence/roi-spacetime-plan.json
python3 "$script" evaluate "$work" "$@"
python3 "$script" verify "$work"
```

