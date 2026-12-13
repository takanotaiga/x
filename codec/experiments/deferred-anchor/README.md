# A3: is enough P-frame detail eligible for a delayed refinement?

**No.** Even assuming perfect recovery of all selected AC coefficients
without transmitting any corrections, the charged opportunity is
**4.697% of the original file**, well below the 15% prerequisite.
This is a cost screen, not a measured compression gain. No new
bitstream, shadow decode or modified references were produced.

## Why check this subset?

The [existing packet ledger](../affine-prediction/observations.json)
for the 3840×304, 33-frame native-width Q24 development strip assigns
107,647 of 311,810 bytes to the four forward P pictures. That is
34.52%, but these packets also contain motion, intra-coded tiles,
subblock predictors, chroma and other syntax. The proposed operation
would not touch all of it. This crop is not the complete native clip.

The idea was to transmit a P preview, decode the intervening B pictures
from **that preview**, then predict deferred detail from the nearest
reconstructed B and transmit corrections before using the final P as
a future anchor. An ordinary B already decoded from the full-detail P
would leak the withheld information. This screen uses **no B predictor**
and gives the proposed method the benefit of perfect recovery instead.
It assumes no collateral cost to subsequent pictures, no extra drift,
and no correction bits. Even that is insufficient here.

## What was actually measured?

One instrumented decode of the unchanged GAL14 file. Tier 0 only,
forward pictures at display indices 8, 16, 24 and 32. Eligible luma
tiles had to be fully visible and use a temporal single predictor:
mode 2 (four 8×8 DCTs per 16×16), mode 3 (a 16×16 DCT), or one
unsplit non-skipped 32×32 temporal region. All higher subbands are
included as 8×8 spectral groups. Skips, partial tiles, child prediction,
intra on P, chroma, I and B are outside the opportunity.

For every eligible group the presence bit and **all** DC syntax,
including each subband's local DC, remain charged. Empty groups have
no AC price. A nonempty group includes its AC stop, positions, levels
and signs after DC coding. A DC-only group can still have a stop bin.
The measured cost per AC span is
`8 × cursor advance + log2(range before / range after)` on the actual
decoder path. It was independently checked against the sum of individual
bin prices. No symbols, model updates or pixels were changed.

| P index | Tiles | Groups | Nonempty | DC only | Eligible AC bits |
|--:|--:|--:|--:|--:|--:|
| 8 | 982 | 3,940 | 1,146 | 105 | 19,275.77 |
| 16 | 1,397 | 5,744 | 1,433 | 492 | 18,400.58 |
| 24 | 1,126 | 6,112 | 1,168 | 181 | 26,802.13 |
| 32 | 1,004 | 8,552 | 1,408 | 135 | 58,387.60 |
| **Total** | **4,509** | **24,348** | **5,155** | **913** | **122,866.07** |

| DCT size | Groups | Nonempty | Eligible AC bits | Fraction of whole file |
|--:|--:|--:|--:|--:|
| 8 | 608 | 390 | 4,759.77 | 0.191% |
| 16 | 15,324 | 3,800 | 76,988.73 | 3.086% |
| 32 | 8,416 | 965 | 41,117.58 | 1.648% |

The 39,621 retained presence and DC bins cost 14,665.28 bits; they
receive **no credit**. Free suppression of 167,881 AC bins exposes
122,866.07 bits or 4.926%. The [fixed protocol](protocol.json)
charges 5,155 selector bits (one per nonempty group including DC-only),
416 bits for four extra length/CRC/termination records (13 bytes each),
and 128 bits for one extra profile header (16 bytes). The remaining
117,167.07 bits are 4.697% of the complete 2,494,480-bit denominator.
All original framing, filters, metadata, predictors and unrelated bins
are retained. This opportunity estimate is conditional on those prices;
it is not a general bound on alternative P-frame coding.

## Verification

With Python 3, no private stream required:

```sh
python3 -B check.py
python3 -B check.py --print
```

The [checker](check.py) recomputes [the totals](results.json) from
[12 aggregate rows](stats.txt): display index, tier, transform size,
tile count, group count, nonempty count, DC-only count, retained bins,
retained bits, AC bins, summed AC bit price, AC cursor bytes and AC
fractional range term. The last two reconstruct the AC price independently.

To reproduce with the exact private stream identified in the protocol,
use `codec/xcodec.cpp` and `codec/global_motion.h` from commit
`a831568528d468ca7ddc7b3b06fdf4c38bfbe7a9` and keep media outside
the checkout:

```sh
umask 077
build=$(mktemp -d)
cp ../../xcodec.cpp "$build/gal14.cpp"
cp ../../global_motion.h "$build/"
patch -s -o "$build/meter.cpp" "$build/gal14.cpp" < meter.patch
g++ -std=c++20 -Wall -Wextra -Wpedantic -Werror -ffp-contract=off \
  -O3 -march=native -I"$build" "$build/meter.cpp" -o "$build/meter"
"$build/meter" decode "$stream" "$build/display.yuv" > "$build/stats.txt"
sha256sum "$stream" "$build/display.yuv"
python3 -B check.py "$build/stats.txt"
```

Both SHA-256 values must match the protocol. [Run identity](run.json):
GCC 14.2, Xeon Platinum 8573C, CPU 3, nice 12, 768 MiB address-space
cap. The one instrumented decode took 16.037 s, peak RSS 33,992 KiB.
