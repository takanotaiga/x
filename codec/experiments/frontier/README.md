# F1: keep multiple residual histories before repricing

**Rejected.** The extra search changed rates by **−0.20% to +0.43%**
against the current Gale family over six matched-quality intervals.
It was 36.20–53.81% larger than the tested AV1 encoder and
11.44–25.30% larger than the HEVC encoder. All six intervals had
sufficient overlap. No decoder syntax or production default changed.

## Complete-stream rates

These are three new native 352×288 I420 prefixes, nine frames each,
not the original demo or the five previous lossless transfer clips.
Each cell is **100 × (experimental / reference − 1)**. Negative is
smaller. PSNR and SSIM match independently over the listed common
range, not at one jointly matched point.

| Source | Metric | Range | vs stock | vs AV1 | vs HEVC |
|:--|:--|:--|--:|--:|--:|
| container | PSNR dB | 35.409–40.838 | +0.32% | +43.53% | +15.13% |
| container | SSIM All | 0.918372–0.965509 | +0.43% | +46.61% | +25.30% |
| football | PSNR dB | 30.770–38.621 | −0.08% | +36.20% | +11.44% |
| football | SSIM All | 0.846823–0.970167 | +0.03% | +53.81% | +25.23% |
| waterfall | PSNR dB | 32.496–39.195 | +0.05% | +42.60% | +12.30% |
| waterfall | SSIM All | 0.867848–0.968826 | −0.20% | +47.74% | +13.70% |

The [predeclared test](protocol.md) required at least 8% savings vs
stock and 10% vs the pointwise better external encoder on every clip
and metric. Here the external envelope coincided with AV1. All 144
ordinary lossy files were separately decoded. Stock forms an ideal
frontier over GAL5/9/11/12/13/14, F1 over its GAL11 and derivatives
12/13/14. There are four quantizers per profile. External controls are
libaom CPU 3 and x265 slow with their own four-point CRF ladders.
All base pictures, refinements, entropy coding and framing count;
no source, uncoded guide or model sidecar is credited to a decoder.

For each metric, remove dominated measured points within each family,
then integrate piecewise-linear log bytes over the four-way overlap.
These **estimates** may interpolate between profiles and depend on
sparse sampling. They are neither direct equal-score encodes nor
comparisons at equal quantizer settings. All 48 F1 streams also
decoded identically on the unmodified portable decoder. The packed
forms were unpacked back to their byte-identical parent streams.
Separately, exact Q=0 searches matched the stock files and reproduced
every original sample on both decoders; they do not enter these curves.

One CIF anchor interval does not establish HD, 4K or long-GOP behavior.
A larger local coefficient frontier alone did not close the observed gap.

## What changed

The original GAL11 quantizer keeps a single partial path ending at each
nonzero zigzag position. Two paths at the same position can have different
future prices. In particular the significance and end contexts depend
on the number of preceding AC terms, and a magnitude context depends on
a low-pass activity state.

The experiment keeps one path per **position × capped AC count × activity**
at actual residual writes, including trial partitions. There are at most
16 states per AC position: one or at least two AC terms, times eight
activity levels. DC-only and no-DC starts are separate. For a transition
to position t, charge the gap, magnitude and sign under the incoming
block probabilities. Distortion can be compared up to a constant:
adding reconstructed transform coefficient r for original coefficient c
changes squared error relative to zero by r(r−2c). Test the original
sign and the nearest magnitude ±1, subject to the decoder limits, at
positions with |c| at least one third of the step. All positions can
remain zero. The maximum subband is 8×8; search work is quadratic in
the number of eligible positions at fixed state and magnitude counts.
No codeword, selector bits or transmitted model are added.

Next reprice the four best terminal states, the existing encoder's
choice and the empty block through the actual frequency syntax. The
price object copies only this subband's 800 contexts and starts with the
live arithmetic range. It updates probabilities after every decision.
Each normalization emits or defers a byte; the low word affects the
split between emitted and deferred, not their sum. The rate estimate is
eight times the normalization count plus log₂(initial range / final range).
With the same λ and coefficient-domain distortion, keep the incumbent
on ties. Blocks without eligible AC bypass the extra search.

This is **not** globally optimal. The first pass merges histories with
different evolving probabilities, the shortlist is finite, the entropy
model can change at repacking, and reconstruction rounding, future
predictions and the display filter can change the final quality. Only
the local estimated objective is protected. The decoder syntax,
motion shortlist and installed codec remain unchanged.

## Checks and replay

The dedicated C++ test compared 1,536 random subbands with the actual
writer. Repriced range, byte count including pending carries, all 800
adapted probabilities and dequantized coefficients matched. The local
objective never worsened; 1,088 test blocks changed. This also passed
ASan/UBSan. Synthetic CLI tests include Q rejection, CRC damage, nine
repeat encodes with stock native/portable decode, and unchanged legacy
command behavior. Standard codec and legacy fixtures passed.

From the repository root, replay measured curves without network or media:

```sh
e=codec/experiments/frontier
sha256sum -c "$e/freeze.sha256"
python3 -B "$e/curve.py"
```

For an independent rerun, use an empty private directory, GCC 14.2
on x86-64 and FFmpeg 7.1.6 with libaom, libdav1d and libx265. The
acquisition step reads frame prefixes from the
[Xiph Derf collection](https://media.xiph.org/video/derf/).
No media or streams are included in the repository.

```sh
set -eu
e=codec/experiments/frontier
d=$(mktemp -d)
sh "$e/build.sh" "$d"
python3 -B "$e/test.py" "$d"
python3 -B "$e/run.py" acquire "$d" "$d/cif"
echo "2e7562cab71fd25a5fd6cf8155c323b13b166278bb4fd805f0c940f81b3b0188  $d/cif/sources.json" | sha256sum -c -
python3 -B "$e/run.py" measure "$d" "$d/cif"
python3 -B "$e/curve.py" "$d/cif/evidence.json"
cmp "$e/evidence.json" "$d/cif/evidence.json"
```

The standalone experimental command writes an ordinary GAL11 stream:

```sh
"$d/frontier" encode-frontier "$d/cif/football.yuv" "$d/example.x" 352 288 9 22
"$d/stock" decode "$d/example.x" "$d/decoded.yuv"
```

Exact reproduction can depend on compiler and external codec builds.
The [records](evidence.json) contain input, packet and reconstruction
SHA-256 values, full byte lengths and decoded measurements; `gal=0`
denotes an external family and its `q` field is that encoder's own CRF.
The supplementary synthetic CLI tests and this write-up are outside the lock.
