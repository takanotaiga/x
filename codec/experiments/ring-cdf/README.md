# R1: causal circular CDFs for exact bytes

**Negative development result.** This replacement for GAL7 sample entropy
reduced whole-file bytes against GAL7 on all eight synthetic inputs. It
lost on all eight against the existing `encode-best` selector. The safe
selector never chose the new syntax. **Do not promote it or spend a real
holdout on it.** This directory is self-contained research evidence; the
public encoder, decoder, format versions and defaults are unchanged.
The opt-in test syntax is unsupported and must not be used for archival storage.

## Result

Complete file sizes in bytes. M is unmodified GAL7, B is unmodified
`encode-best` (selected GAL10 in every case), R is the **uncapped**
candidate and S is its optional fallback selector. Percentages are
`100 × (R/B − 1)`; positive means worse. Seeds are in draw order in
[seeds.json](seeds.json).

| History | Seed | M | B | R | S | R vs B |
|---|---:|---:|---:|---:|---:|---:|
| Pan | 1 | 63,425 | 42,625 | 61,768 | 42,625 | +44.91% |
| Grain | 1 | 219,194 | 206,354 | 215,076 | 206,354 | +4.23% |
| Detail | 1 | 180,737 | 167,456 | 178,923 | 167,456 | +6.85% |
| Cut | 1 | 23,753 | 3,781 | 10,008 | 3,781 | +164.69% |
| Pan | 2 | 63,225 | 42,339 | 62,216 | 42,339 | +46.95% |
| Grain | 2 | 220,048 | 206,986 | 215,852 | 206,986 | +4.28% |
| Detail | 2 | 181,012 | 167,394 | 179,215 | 167,394 | +7.06% |
| Cut | 2 | 21,010 | 3,725 | 10,929 | 3,725 | +193.40% |
| **Bytes summed** | | **972,404** | **840,660** | **933,987** | **840,660** | **+11.10%** |

The prespecified **geometric mean** ratio across whole files was 18.32%
smaller than M but 45.93% larger than B. The sum-of-bytes comparison
against M was only 3.95% smaller. The two short palette-heavy cut cases
account for 23,826 of the 38,417 bytes saved against GAL7, yet cost
13,431 **more** bytes than B. On the largest relative outlier (cut 2),
R reduced GAL7's 21,010 bytes to 10,929, while B chose GAL10 at only
3,725. So +193.40% is a comparison to a different, much smaller plan,
not evidence that changing sample entropy alone tripled the size.
The [gate](protocol.md) requires wins
over **both** controls; the fallback cannot mask a regression. No
external-codec, real-content, speed, or large-frame inference follows.

All 32 main decodes plus eight portable candidate decodes matched the
entire original YUV420p8 buffers byte for byte. Each decode ran as a new
process in a new directory containing only the bitstream; encoder input
files were already gone. Each S stream matched B byte for byte. For all
eight inputs, patched `encode-mix` also reproduced the original GAL7 bytes.
[Results](results.json) give full stream and decoded hashes, actual
profiles and all packet sizes. Each file contains one checksummed 16-byte
header, seven 8-byte packet length/CRC records and all payload bytes,
including range termination. These sizes and CRCs were checked during
the run. The two seeds were drawn **after** freezing implementation,
stimuli and gate. There was one measurement pass, no parameter search,
no external footage and no subsequent retest on a different seed.

## What changed

- [The opt-in patch](opt-in.patch) builds a temporary binary at the
  pinned base. Experimental byte tag 240 in its existing version field
  is for this test only, not a public profile allocation. The original
  decoder rejects it. R requires Q=0, uses GAL7 anchors, motion and full
  signaled linear prediction filters, and replaces only the sample
  entropy law. No external weights, uncharged signaling or sidecars.
- [RingCDF](ring.h) estimates probabilities of the **same byte interval**
  in translated or reflected modulo-256 coordinates centered on the
  fitted value, west, north, clipped gradient, median edge predictor,
  zero (the raw marginal), and, on inter pictures, motion compensation
  and a median correction to it. The fitted-coordinate reflection uses
  the fractional prediction sign. Circularity is a permutation of the
  complete alphabet, never a lossy wrap of a reconstruction.
- Each coordinate has integer histograms at three activity resolutions.
  Rotated prefix sums come from Fenwick trees. Counts back off through
  the coarser histograms, age at 8,192 observations, and are mixed by
  decoder-synchronous posterior responsibilities plus a uniform law.
  The encoder and decoder evaluate eight binary CDF splits per pixel,
  then update from the **decoded** byte. No lookahead enters these
  counts or weights.
- S tries the six original exact plans plus R using actual complete
  encoded byte counts, retaining the original winner on ties. It
  regenerates the selected stream without wrapping it. S is a byte-size
  guard, not a runtime optimization or a compatibility guarantee if R
  wins: in that case the test decoder is required.

**Scope of the failure.** Each seven-picture R stream, like M, still
visits 7 × 3 × 64 × 15 = 20,160 coefficient-zero decisions before any
nonzero coefficient syntax. These are adaptive decisions, **not** a
fixed number of bits. GAL10 can inherit a whole filter bank or pool fits.
No byte attribution to filters alone is possible from this comparison:
GAL10 also differs in coding and motion. The candidate's new model
requires roughly 6.4 MiB of counters and weights. Per sample it evaluates
eight range decisions and 144 intra or 192 inter histogram-prefix
queries for the split points alone, before updates. The result does not
justify that cost for this screen. No second mechanism was tested.

## Reproduction

From the repository root, with Git history containing the pinned base,
GCC (tested on Linux x86-64, GCC 14.2.0), and Python 3.12:

```sh
exp=codec/experiments/ring-cdf
python3 -B "$exp/check.py"       # check sealed files, stimuli and recorded evidence
out=$(mktemp -d)
bash "$exp/build.sh" "$out"     # private copy only, includes histogram and CLI tests
CPU=4 bash "$exp/launch.sh" "$out" "$exp/seeds.json" "$out/replay.json"
cmp "$out/replay.json" "$exp/results.json"
```

Choose any idle logical CPU available on the reproduction machine.
The launcher checks for 90% idle over two seconds, pins one CPU, sets a
4 GiB address-space limit and limits the screen to under five minutes.
The check script recomputes input digests, byte arithmetic, selector
identity from the recorded hashes and the gate; only a full replay
regenerates the streams. Compiler/platform differences in the inherited
floating-point encoder fit can affect byte-for-byte replication.

Base: `1e60e358b3cddbad293d7208ba5c548ea2e33846`. SHA-256 of
[freeze.sha256](freeze.sha256) before the draw:
`530a8a4395fdada78528299304b1cd346f215fb7c31518c5ff8dbe2c38fd845c`.
