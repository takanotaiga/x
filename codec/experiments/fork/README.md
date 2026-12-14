# Fork: causal votes on reachable residuals

**Opt-in result, not promoted.** On five new eight-picture CIF prefixes,
Fork was smaller than the existing `encode-best` on all five but missed
the [predeclared](protocol.md) **2% geometric mean** improvement: it
reached **1.71%**. Versus the smallest of four tested external encodes
per input, Fork saved 9.17–12.62%. Much of that margin was already in
Gale. This is about exact recovery of decoded I420 bytes on these short
clips, not a result for full-length, 4K, lossy, AV2 or VVC encoding.
Stock behavior and public formats are unchanged.

## Transfer

Eight full 352×288 YUV420p8 frames per source (1,216,512 bytes), no
resampling or additional lossy generation. Each row starts at frame 0
of an [Xiph Derf collection](https://media.xiph.org/video/derf/) Y4M file
and preserves its cadence. The five sources were reserved for this
test, not parameters for a second fit. [Source URLs, hashes, and all
measurements](transfer.json) are provided without media. The originals'
earlier processing histories are not established.

Sizes in bytes; E is the smallest external file in each row. F = Fork
alone, no stock fallback. B = stock `encode-best`, which chose GAL10
in all cases. Deltas are 100 × (size / comparator − 1).

| Input | F | B | AVC | HEVC | AV1 | FFV1 | F/B Δ | F/E Δ | B/E Δ |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| akiyo | 153,505 | 157,398 | 175,674 | 179,184 | 178,394 | 372,806 | −2.47% | −12.62% | −10.40% |
| bus | 459,918 | 467,164 | 538,057 | 542,891 | 509,124 | 618,439 | −1.55% | −9.66% | −8.24% |
| coastguard | 452,142 | 458,198 | 524,479 | 531,845 | 498,492 | 602,537 | −1.32% | −9.30% | −8.08% |
| foreman | 375,415 | 381,721 | 425,093 | 433,333 | 420,762 | 480,844 | −1.65% | −10.78% | −9.28% |
| mobile | 492,218 | 500,058 | 588,522 | 554,582 | 541,897 | 739,296 | −1.57% | −9.17% | −7.72% |
| Sum | 1,933,198 | 1,964,539 | 2,251,825 | 2,241,835 | 2,148,669 | 2,813,922 | −1.60% | −9.91% | −8.45% |

E sums to 2,145,949 bytes: x264 for akiyo, libaom for the other four.
The final row compares sums, not a single-codec stream, a geometric
mean or a statistical confidence interval. Fork saved 31,341 bytes
over B. All transfer gate conditions except the geometric mean passed.

All 30 fresh decodes plus five independently compiled portable F
decodes matched the entire corresponding input byte for byte. The
native and portable decoders share the same source, not independent
implementations. Each decoder ran separately in a temporary directory
with only the stream, no original, sidecar or external weights.

External tools are **comparison only**. FFmpeg 7.1.6 invoked x264 veryslow
QP 0, x265 slow lossless, libaom AV1 CPU-used 3 CRF 0 unconstrained,
and FFV1 v3 context 1 with four slices and checksums. x264 SEI removed,
x265 encoder info disabled. We counted the entire AVC/HEVC Annex B and AV1
OBU streams, and FFV1 video packet bytes plus the decoder's configuration
bytes, not the Matroska container. All motion, model data, range
termination, headers and checksums are billed to F and B. Specific
implementations and settings are not lower bounds for their standards.

## How the experiment works

[The opt-in patch](opt-in.patch) retains GAL10's anchor ordering, motion
searches, predictor fits and exact samples. It tries both GAL10 motion
objectives under the new code, selecting the smaller complete file with
the original search winning a tie. It **does not** compare against stock
profiles to choose F. All trial filter banks are repriced with their own
copy of the new state. The selected filters can therefore change.

At a pixel with integer predictor p, the maximum possible magnitude is
max(p,255−p). Each magnitude fork narrows the live interval. If only one
branch is possible, no bit is sent. At the leaf the sign is free when
only one of p±m is a valid byte. Otherwise the model starts with the
original GAL10 probability, including the original pooled suffix prior.
The old priors still learn implied symbols.

[The integer calibrator](fork.h) maps votes from west, north, diagonals,
edge extrapolations, motion, corrected motion and the four most recently
used distinct bytes to *absent / zero-branch / one-branch* at this fork.
It also uses distance to the byte limits, votes for full and studio swing
endpoints (only hints), predictor confidence and a causal horizontal and
vertical residual-amplitude estimate. Twenty-one active bins correct
the log odds; the observed bit updates the active weights. Five 16,384
entry banks cost 320 KiB per state with 32-bit ints. Both ends initialize
the same state. This adds decoding work, and trial encodes are costly.
No speed conclusion is intended. Tag 241 requires this test decoder and
Q=0; do not use this experimental syntax for archival storage.

## Development screen

[Two fresh seeds](seeds.json) drawn after locking [the candidate and
test](freeze.sha256); same public synthetic scene generator as the
earlier [R1](../ring-cdf/README.md) experiment, **different seeds**.
The 194×114×7 clips include nonaligned edges. Every B and F decode,
plus a portable F decode for each, matched the complete synthetic source.
[All recorded packets and hashes](development.json).

| Family | Seed 1 B | Seed 1 F | Seed 2 B | Seed 2 F |
|---|---:|---:|---:|---:|
| Pan | 42,907 | 42,553 | 42,479 | 42,551 |
| Grain | 206,737 | 204,818 | 207,342 | 205,297 |
| Detail | 167,005 | 165,232 | 167,374 | 165,601 |
| Cut | 3,698 | 2,641 | 3,874 | 2,658 |

Development passed with seven wins, a **0.17% regression** on pan 2,
and 9.07% geometric mean saving. That figure is inflated by the tiny
palette cuts. The sum drops only 1.20% (841,416 to 831,351 bytes);
excluding the two cuts reduces that to 0.93%. The transfer set,
[measurement script and development records](transfer-freeze.sha256)
were fixed before fetching the five video prefixes. No re-tuning.

## Reproduction

Run from the repository root. Baseline source at
`733d2cc1a986337b2648f729c4e8c6fc12e83546`, Debian GCC 14.2.0, x86-64,
Python 3.12, FFmpeg with the listed encoders and dav1d. The offline check
uses only Python's standard library, regenerates synthetic hashes, and
recomputes the recorded accounting and decisions. It cannot independently
decode omitted media. Test builds patch a copy only.

```sh
set -eu
exp=codec/experiments/fork
python3 -B "$exp/verify.py"
out=$(mktemp -d)
sh "$exp/build.sh" "$out"
python3 -B "$exp/screen.py" "$out" "$exp/seeds.json" "$out/development.json"
cmp "$out/development.json" "$exp/development.json"
# Optional: the next command contacts Xiph. Keep the work directory private.
python3 -B "$exp/transfer.py" acquire "$out" "$out/cif"
sha256sum "$out/cif/sources.json"
python3 -B "$exp/transfer.py" measure "$out" "$out/cif"
cmp "$out/cif/transfer.json" "$exp/transfer.json"
```

The scored source-manifest SHA-256 was
`57961d8596d05814815ddfa358a6afef90b2db87349c07eae5fa8c8ba79b9e45`.
Stop if it differs. Codec builds, floating-point fits and container
metadata can vary between machines. Inspect differences before comparing
results. The runner uses at most two concurrent scoring workers; child
processes have a 4 GiB address-space limit and a 120 s timeout.

[Support test](check_fork.cpp): all 131,072 (prediction, raw byte,
sign orientation) paths matched a direct enumeration of surviving bytes;
1,802,064 non-implied decisions. The [CLI tests](test_cli.py) exercise 20
additional streams, odd edge blocks, exact native and portable decodes,
old decoder rejection, malformed input, truncated payloads, checksum
errors and path aliases. On the experimental build the original
`tests/codec_smoke.py`, `codec/test_codec.py` and `codec/test_legacy.py`
also passed.
