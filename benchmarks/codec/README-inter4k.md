# Native 4K two-picture exact probe

GAL7 used **20.43% fewer bytes** than JVET VTM 24.0 low-delay lossless
for frames 0 and 1 from the previously seen demo. Both streams decoded
byte-for-byte to the same unscaled 3840×2160, 30 fps I420 input.
This is one two-picture prefix, not a complete GOP, the full clip or a
claim about other encoder settings or sources.

[Fixed plan](evidence/inter4k-plan.json) ·
[Measurements](evidence/inter4k-results.json) ·
[Runner](inter4k.py) ·
[Separate first-picture probe](README-intra4k.md)

| Mode | Complete stream bytes | Encode (s) | Decode (s) | Encode peak RSS (KiB) | Decode peak RSS (KiB) |
|---|---:|---:|---:|---:|---:|
| GAL7 encode-mix Q0 | 5,765,060 | 5.096 | 3.827 | 99,456 | 89,624 |
| VTM 24.0 low-delay + lossless, temporal filter off | 7,245,224 | 2,264.487 | 7.441 | 1,449,380 | 1,102,916 |

The rate change is 100 × (GAL7 bytes / VTM bytes − 1), using complete
streams including headers. No estimate of second-picture cost was made
by subtracting the separate single-picture stream.

### What the temporal check establishes

The VTM encoder and the separate VTM decoder independently reported:

| Picture order count | Slice type | Active L0 references | Active L1 references |
|---:|:---:|---|---|
| 0 | I | None | None |
| 1 | B | POC 0 | POC 0 |

The second picture is an inter-type picture with a prior reference
available in both lists. That does **not** establish which blocks used
inter prediction, or whether any did. No block statistics were collected.

The VTM reconstruction and each standalone decode matched the two
individual reference hashes and all 24,883,200 bytes together (SHA-256
`58d46a0a437cb99376a482aea291ddf889e12e9ce1fcdb1ffa0ef92ecfbbeb40`).
The first frame also matched the earlier first-picture study. The [plan](evidence/inter4k-plan.json)
records the two hashes, binary/configuration pins and complete argument lists.

### Resource limits and verification

The serial run took 2,342.925 seconds including extraction, checks and
guard waits. All commands ran on CPU 4 after ≥90% idle over 12 seconds
and >6 GiB of available memory. Every process had a 4 GiB address-space
limit. Peak RSS is each child's Linux `wait4` measurement. Wall times on
the shared host are diagnostic, not throughput claims.

One 7,200-second watchdog covered all steps. The child cutoff was 7,140
seconds from the same origin. No guard or deadline failed. The protocol
forbids retries and withholds sizes and deltas on incomplete runs.

Offline checks require only Python, the two JSON records and the
[hash-pinned helper](intra4k.py):

```sh
python3 benchmarks/codec/inter4k.py verify benchmarks/codec/evidence
python3 -m unittest discover -s benchmarks/codec -p test_inter4k.py
```

For a separate Linux replication use the pinned local video-only file,
binaries and VTM configurations and a new private work directory outside
the checkout. The runner freezes the input and per-frame hashes before
the first codec command. Do not commit the work directory, logs or media.

```sh
set -eu
umask 077
script=benchmarks/codec/inter4k.py
work=$(mktemp -d)/study
timeout --signal=KILL 7200s python3 -B "$script" run "$work" \
  --source "$clean_mp4" --gal7 "$gal7" --bin-dir "$bin_dir" --cfg-dir "$vtm_cfg_dir"
cmp "$work/inter4k-plan.json" benchmarks/codec/evidence/inter4k-plan.json
python3 -B "$script" verify "$work"
```
