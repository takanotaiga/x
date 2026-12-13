# GAB8: bounded reference frames, independently seekable chunks

**Research prototype only.** The production codec, its defaults and GAL8
bitstream are unchanged. This ablates the exact-reference cost identified
in the [GAL8 frame ledger](README-near-map.md). The [frozen protocol](gab8-plan.json)
and input generator were registered [before encoding](https://github.com/takanotaiga/x/commit/412dbf2efdebebded1e230b3e765acae733eec25).
It compares Gale variants, **not** other codecs. It does not establish
a 4K or general rate advantage.

## What changed

Each GAB8 stream has two independently decodable six-picture chunks.
The exact control (mode 0) preserves GAL8's lossless anchors. Mode 1
applies the existing bounded residual quantizer to every reference,
including restart pictures. For a positive bound B the stride is 2B,
with midpoint ties toward zero. The decoder predicts from reconstructed
samples, as does the actual encoder reconstruction loop. Clamping to the
sample range cannot increase the absolute error. This does not make a
given bound equivalent to a fixed mean distortion.

A 44-byte header in this test contains magic, geometry, frame count,
bound, mode, restart length, three offsets and CRC. All 12 picture
packets retain their original lengths and checksums. Both modes use
identical framing, restart boundaries and schedule search. Random access
decodes one indexed six-picture group, not just a single isolated frame.
The third comparator is the original unsegmented GAL8. The full streams
include every restart, header, index, model and payload byte.

## Results

Two previously seen Xiph sources; **new, spatially disjoint** 256×144
peripheral crops, 12 frames each. FourPeople frames 0–11 were development;
blue_sky frames 12–23 were validation with no retuning. Entries are
GAB8-1 mean byte changes over strictly overlapping measured frontiers,
estimated **separately at matched PSNR / SSIM**. Negative is smaller.
B1/B2 is primary; adding B4 is only a sensitivity check.

| Window | Reference | B1/B2 | B1/B2/B4 |
|---|---|---:|---:|
| Development | Unsegmented GAL8 | −9.60% / −6.81% | −14.50% / −8.83% |
| Development | Indexed exact | No overlap | −26.42% / −22.07% |
| Validation | Unsegmented GAL8 | −20.69% / −19.74% | −28.97% / −28.29% |
| Validation | Indexed exact | −27.05% / −25.04% | −35.85% / −32.52% |

These are short, sparse curves. The primary validation overlaps versus
unsegmented GAL8 are 49.233–51.277 dB and 0.989957–0.993677 SSIM;
versus indexed exact they are 50.313–51.277 dB and 0.992472–0.993677.
No extrapolation. At the **same bound**, GAB8-1 used fewer bytes but
had lower PSNR and SSIM in every pair. Do not present same-bound
savings as equal-quality savings.

A direct validation pair needs no interpolation: GAB8-1 B1 took
**80,295 bytes**, 51.277 dB, 0.993677 SSIM, peak 1; stock GAL8 B2
took **82,151 bytes**, 49.233 dB, 0.989957 SSIM, peak 2.
[All 18 points](evidence/gab8-results.json) include full-stream and decoded
hashes, integer per-frame error audits and both comparison methods.

## Checks and reproduction

All 18 native encodes were repeated byte-identically. New processes
decoded each stream with the native binary and a separately compiled
portable build with explicit SIMD disabled. Every Y/U/V sample obeyed
its bound. The 12 indexed streams also passed 144 nonsequential frame
seeks and corruption isolation in both directions: a damaged chunk fails
its own checksum while the other remains accessible.

From `benchmarks/codec/`, validate the stored evidence without encoding:

```sh
python3 -m unittest -v test_gab8.py
python3 gab8_check.py --verify evidence/gab8-results.json
```

To rerun, use a full checkout with the pinned historical source available.
Keep everything in a **private scratch directory**. Do not patch the
active codec. The runner needs Python 3.11+, FFmpeg, and the original
Y4M files or their byte-exact first 24 frames as described by the
[prior manifest](heldout-near-plan.json).

```sh
# Start in benchmarks/codec/. Set INPUTS to the directory holding both Y4M files.
rev=4462ea6af2a67861a3a9360ede2366973acc7870
work=$(mktemp -d)
git show "$rev:codec/xcodec.cpp" > "$work/xcodec.cpp"
git show "$rev:codec/global_motion.h" > "$work/global_motion.h"
cp gab8.cpp gab8.patch "$work/"
(
  cd "$work" || exit 1
  patch -s -o gab8_impl.inc xcodec.cpp < gab8.patch
  g++ -std=c++20 -O3 -ffp-contract=off xcodec.cpp -o stock
  g++ -std=c++20 -O2 -DXCODEC_PORTABLE -ffp-contract=off xcodec.cpp -o stock-portable
  g++ -std=c++20 -O3 -ffp-contract=off gab8.cpp -o gab8
  g++ -std=c++20 -O2 -DXCODEC_PORTABLE -ffp-contract=off gab8.cpp -o portable
)
python3 gab8_check.py --inputs "$INPUTS" --build "$work" --out "$work/run"
python3 gab8_check.py --verify "$work/run/gab8-results.json"
```

Run on one CPU. Test-only limits: at most 1024×1024 and 4096 pictures,
six per restart. To read zero-based frame `i`, use
`gab8 frame INPUT.bin OUTPUT.yuv i` with a fresh output path.
