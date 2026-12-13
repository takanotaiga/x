# S1: can a 4-bit spectral occupancy map pay for itself?

**No, under the frozen omission rule on this strip.** Even if the
decoder knew every proposed map for free, only 2.516% of the original
file’s equivalent length was forced. Charging the causal model gives
an estimated **1.209% increase**. The 3% gate failed, so no stream
or new decoder was built.

This was **one instrumented decode** of the previously measured
[GAL14 Q24 strip](../../REPACK_RESULTS.md), 3840×304 ×33 pictures,
311,810 bytes. No re-encode, new filter or quantizer search. The decoded
I420 SHA-256 matched the unmodified display. This is not a full 4K
sequence or a result on a blind validation set.

## What is large, and what is removable?

Each decision in the packed picture decoder is charged
`8 × bytes consumed + log2(range before / range after)`. Fractions
telescope over a packet. The remaining file budget includes headers,
packet framing, range termination and delayed display filters.

| Picture-bin family | Equivalent bytes | Share of entire file |
|:--|--:|--:|
| AC stop and position | 90,703.5 | 29.09% |
| Structure, including motion and mode choices | 84,058.6 | 26.96% |
| Coefficient magnitudes | 67,995.3 | 21.81% |
| Coefficient signs | 43,646.2 | 14.00% |
| Coded group and DC presence | 19,095.5 | 6.12% |
| In-loop restoration | 326.5 | 0.10% |
| Outside picture bins | 5,984.3 | 1.92% |

This is **allocation, not waste**. The four spectral families account
for 71.02% of file size; eliminating their cost would also eliminate
information about the picture. The probe asks a much narrower question.

Within each coded 8×8 spectral group, mark which of the four 4×4
quadrants contain at least one nonzero AC coefficient. DC does not
count. Include subbands from larger transforms and DC-only groups
(mask zero); an entirely empty group keeps its existing empty bit
and gets no map. This yields 76,709 maps. A decoder knowing the mask
can force a continuation if some active quadrant is still unseen,
or force a stop if no admissible position remains. It can also skip
a position in an empty quadrant, force the last opportunity to
populate an unseen quadrant, or force the only remaining candidate
position in a continuing run. Every such inference was checked against
the actual symbol. These rules covered 224,956 binary decisions,
many of them already very cheap, totaling 62,764.35 fractional bits.

## Side-information charges

All models use the same omission rules. The context key is the
temporal tier, exact transform syntax base, prior activity and DC
presence. There are 420 observed keys. Negative change means smaller.

| Assumed map charge | Side cost in bits | Net byte change | Net rate |
|:--|--:|--:|--:|
| Free oracle, not a codec | 0 | −7,845.5 | −2.516% |
| Four raw bits per group | 306,836 | +30,509.0 | +9.784% |
| Same-strip fitted entropy | 82,458.29 | +2,461.7 | +0.790% |
| Causal adaptive KT | 92,917.36 | +3,769.1 | +1.209% |

The same-strip fitted price is the empirical 16-symbol entropy in
each fixed context. It uses future information and **does not charge
for transmitting fitted tables**. It is not a realizable gain or a
general lower bound. The causal Krichevsky–Trofimov (KT) price uses
`(count + 1/2) / (total + 8)` in each context before observing a map.
Both are idealized code lengths, not physical files. The retained
symbols keep their recorded conditional prices and the old history
is updated even for omitted symbols. A different probability model,
new ordering, finite-precision renormalization or changed quantization
can change those costs. This diagnostic is not evidence against
support modeling in general.

## Check and reproduce

The [protocol](protocol.json) was fixed before the decode.
[Aggregate counters](stats.txt) contain one line per tier (0: I/P,
1–3: B hierarchy), then histogram counts keyed as above; no source
or reconstructed samples. Each layer line gives tier, groups, forced
symbols, omitted bits, KT bits, then symbol count and bit cost pairs
in the order `structure, restoration, present_dc, ac_position, level,
sign`. The [checker](check.py) recomputes all totals from the recorded
counters and independently verifies the causal KT price using the
Dirichlet marginal likelihood of the unordered counts.

```sh
python3 -B check.py
python3 -B check.py --print
```

For a direct replay use the exact private stream identified in the
protocol and original `codec/xcodec.cpp` and `codec/global_motion.h`
at commit `a831568528d468ca7ddc7b3b06fdf4c38bfbe7a9`.
This patch is instrumentation only, not a default change. GCC 14.2
on the original shared Xeon Platinum 8573C, CPU 3 nice 12, 768 MiB
address limit: 11.625 seconds and peak RSS 34,016 KiB in one decode.

```sh
build=$(mktemp -d)
cp ../../xcodec.cpp "$build/gal14.cpp"
cp ../../global_motion.h "$build/"
patch -s -o "$build/meter.cpp" "$build/gal14.cpp" < meter.patch
g++ -std=c++20 -O3 -march=native -ffp-contract=off -Wall -Wextra -Wpedantic -Werror \
  "$build/meter.cpp" -o "$build/meter"
"$build/meter" decode "$stream" "$build/display.yuv" > "$build/stats.txt"
sha256sum "$stream" "$build/display.yuv"
python3 -B check.py "$build/stats.txt"
```

Compare both SHA-256 values with the protocol. The recorded
[build identity](run.json) and [numerical result](results.json)
refer to the original run.

