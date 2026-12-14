# GAL7 transfer: two independent 4K picture pairs

On the normalized raw prefixes, GAL7 is **2.45% smaller** than the smallest
tested control for Synthetic City (AV1), and **2.29% smaller** for Winter
Drive (FFV1). These are modest gains, not a broad compression breakthrough.
On different inputs produced by an extra lossy AVC generation, the
corresponding margins are **21.15%** and **28.02%**. That makes source
history an important variable to control in future tests.

Each table reports bytes. Parentheses give
`100 × (GAL7 bytes / control bytes − 1)`; negative means GAL7 is smaller.
All 16 scored streams decoded to exactly their own condition's input.
Two frames per source cannot characterize a GOP, a full sequence, VVC,
AV2, a lossy quality curve or a wider population of clips.

### Primary: normalized directly from raw 4:4:4

[First comparisons](primary.json) · [Fixed plan](plan.json)

| Sequence | GAL7 | x265 HEVC | libaom AV1 | FFV1 |
|---|---:|---:|---:|---:|
| Synthetic City | 3,967,089 | 4,253,807 (-6.74%) | 4,066,773 (-2.45%) | 6,696,653 (-40.76%) |
| Winter Drive | 6,262,803 | 8,411,000 (-25.54%) | 7,445,449 (-15.88%) | 6,409,639 (-2.29%) |

### Separate check: normalized samples after one AVC generation

Each input now includes one lossy libx264 medium CRF 23 pass, B-frames off,
one thread, then native H.264 decode. This is a source-history test, not
an AVC competitor or a way of shrinking the primary streams losslessly.
Only compare codecs within one row. The extra pass was specified before
testing; it ran only after all primary streams passed. [Changed input
hashes](preserve.json) were fixed before starting the [second set](secondary.json)
with unchanged lossless settings.

| Sequence | GAL7 | x265 HEVC | libaom AV1 | FFV1 |
|---|---:|---:|---:|---:|
| Synthetic City | 1,726,056 | 2,543,932 (-32.15%) | 2,189,121 (-21.15%) | 3,182,408 (-45.76%) |
| Winter Drive | 1,075,970 | 2,256,574 (-52.32%) | 1,806,624 (-40.44%) | 1,494,788 (-28.02%) |

### Frozen design and checks

Gale [`1e60e35`](https://github.com/takanotaiga/x/commit/1e60e358b3cddbad293d7208ba5c548ea2e33846),
`encode-mix` Q=0 (GAL version 7), not best-of-N. No tuning or changing
the implementation on these clips. [plan.json](plan.json) fixes the two
prefixes, raw and normalized digests, per-frame digests, byte-order checks,
binaries, acquisition/conversion/measurement code, commands, order and
preflight limits **before** the first scored encode. SHA-256:
`825e26afec3cfc5ec6640c3f807e4a49fe13e7a612e23acfe564ddfdfc9052fb`.

- **Sources and changes.** Ultra Video Group, Tampere University,
  [UVG-VCM](https://ultravideo.fi/UVG-VCM/index.html), **Synthetic City**
  (8-bit) and **Winter Drive** (16-bit), [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/).
  T. Partanen, M. Anttila, R. Kortelahti, G. Gautier, A. Mercat and J. Vanne,
  [UVG-VCM: Benchmarking dataset for machine-oriented visual data compression](https://ieeexplore.ieee.org/document/11618360),
  QoMEX 2026. Each input uses frames 0 and 1 of 600, 3840×2160 at 60 fps.
  Two strict HTTP 206 range requests, 49,766,400 and 99,532,800 bytes
  respectively (149,299,200 total). No preview videos, annotations, audio,
  clips, source frames or bitstreams are included here.
- **Normalization.** Interpret each frame as planar Y, U, V 4:4:4.
  Preserve the luma grid; no spatial resize, crop, matrix, range or transfer
  conversion. For each output chroma sample, sum an aligned nonoverlapping
  2×2 source block; for luma use one sample. Divide that sum by the number
  of samples times 1 (8-bit) or 256 (16-bit), rounding half up once and
  saturating at 255. The result is planar Y, U, V 8-bit 4:2:0 (I420).
  This **changes** the original; no exactness claim for the 4:4:4 files.
- **Winter Drive byte order.** Little-endian inferred, not specified by
  the dataset page. Sum absolute differences between all adjacent samples
  horizontally and vertically for both interpretations. Require nonzero
  little-endian variation and strictly greater than 4× as much variation
  for big-endian in **every** plane, direction and frame; otherwise stop.
  Observed BE/LE horizontal and vertical ratios, respectively:

  | Frame | Y | U | V |
  |---|---:|---:|---:|
  | 0 | 60.49 / 60.93 | 239.34 / 233.97 | 101.76 / 104.01 |
  | 1 | 59.88 / 60.27 | 237.04 / 231.80 | 100.75 / 102.91 |

  Raw sums in `plan.json:winter_variation` are frame, plane (Y=0),
  horizontal LE, horizontal BE, vertical LE, vertical BE.
- **Comparators.** x265 4.1+1-1d117be slow lossless (no encoder info SEI),
  libaom 3.12.1 CPU-used 3, CRF 0, unrestricted bitrate, lag 35,
  FFV1 v3 context 1, four slices and slice CRCs. Entire GAL7, HEVC Annex B
  and AV1 OBU streams counted. For FFV1, add the two video packet lengths
  and decoder configuration bytes; exclude Matroska framing. The FFV1
  stream hash covers the saved container; its incidental metadata can vary.
  These are specific implementations/settings, not optima over each standard.
  External software is for controls only, not linked into Gale.
- **Acceptance.** For every scored stream, an independent process decodes
  without a source argument, after removing the local input link. Use
  Gale's standalone `decode` mode (same implementation, not a second Gale
  decoder), native FFmpeg HEVC/FFV1 or dav1d 1.5.1 for AV1. Require clean
  exits, no error logs and byte equality to that condition's complete
  24,883,200-byte input. Record SHA-256 of both frames separately as well
  as the concatenation. FFmpeg rescaling/pixel-format conversion is disabled.
- **Run limits.** Linux x86-64, one logical CPU (4), 4 GiB address-space
  limit per child, 180 seconds per encode/decode/probe, no retries.
  Preflight each encode/decode pair: ≥90% idle over two seconds, >6 GiB
  host memory available. The entire study including setup had a 20-minute
  wall budget. Timings are diagnostics only.

### Verify or reproduce

Run from this directory. Offline record verification needs only Python 3
on Linux; it checks the frozen plan and scripts, record digests, frame
hash chains, complete method sets, accounting and exit/guard fields.
It cannot re-decode streams that are not distributed.

```sh
python3 -B check_transfer.py
```

For a **new** run use Linux, a clean private work directory outside the
checkout and the pinned revision's codec. The reference used GCC 14.2.0,
Python 3.12.16 and FFmpeg 7.1.6. An idle CPU is required. The two explicit
`get_prefix.py` calls below contact the dataset host; nothing downloads
during the offline check. Do not commit the temporary directory. Example
from this directory in an existing git checkout containing that commit:

```sh
set -eu
umask 077
ulimit -v 4194304
cpu=4
here=$PWD
work=$(mktemp -d)
rev=1e60e358b3cddbad293d7208ba5c548ea2e33846
git -C "$(git rev-parse --show-toplevel)" archive "$rev" codec | tar -x -C "$work"
cd "$work"
on_cpu() { taskset -c "$cpu" "$@"; }
run() { on_cpu python3 -B "$here/transfer.py" "$1" "$work" --seconds "${2:-600}"; }
on_cpu g++ -O3 -march=native -std=c++20 -ffp-contract=off codec/xcodec.cpp -o xcodec
on_cpu g++ -std=c++20 -O3 -Wall -Wextra -Werror "$here/normalize.cpp" -o normalize
for name in SyntheticCity WinterDrive; do
    on_cpu python3 -B "$here/get_prefix.py" "$name" "$work" > "$name-info.json"
done
on_cpu ./normalize SyntheticCity
on_cpu ./normalize WinterDrive > endian.txt
run freeze
sha256sum plan.json
run primary 635
run audit
on_cpu python3 -c 'import json; assert all(r["accepted"] for r in json.load(open("primary.json")))'
```

Optional separate history experiment, from the same shell, only with
all eight primary matches and sufficient time left (at least 400 seconds
before starting `preserve` in this run):

```sh
run preserve 500
sha256sum preserve.json *-avc.i420
run secondary 540
run audit
on_cpu python3 -c 'import json; assert all(r["accepted"] for r in json.load(open("secondary.json")))'
```

Programs are run serially. An incomplete group is not a result; discard
its ratios if a guard, subprocess or exactness check fails. `run audit`
checks the local artifacts against the new run's own records. Compiler,
ISA, library and AVC input differences may change hashes: compare them
explicitly. The published checker pins this run's JSON (including times),
not a subsequent run. Before publication its `--artifacts` mode also
re-read every available stream and reconstruction, checked FFV1 packet
accounting and GAL7 headers, and independently recalculated 3,426
normalized samples per source from the downloaded raw prefixes.
