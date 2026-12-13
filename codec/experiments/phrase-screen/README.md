# D1: replacing whole spectral groups by dictionary references

**Stopped before building a coder.** The dictionary matched 51.78% of
nonempty groups, but those matches were cheap to begin with. Their
original syntax averaged **6.29 bits per hit**; the proposed index
alone would cost **8.57**, before hit/literal decisions. Including all
charges, the estimate is **6.164% larger**, not the required 10% smaller.

This is one instrumented decode of the existing
[GAL14 Q24 development strip](../../REPACK_RESULTS.md), 3840×304 ×33,
311,810 bytes. The [decision and accounting rules](protocol.json) were
frozen before measuring. No new file was encoded. These are conditional
bit costs, not compression results against another video codec.

## What was checked exactly?

A single 4,096-entry list starts empty and follows actual decoder order.
Each entry is the complete 64-element signed level vector of one
nonempty 8×8 spectral group, including groups inside larger transforms.
The keys are levels **before** dequantization, so the same key can be
reused with a different step or plane. An exact match selects its old
zero-based rank and moves to the front. A miss inserts a literal at
the front, evicting the oldest entry if necessary. The current group
cannot supply its own match. No external dictionary is required.

The original presence bin remains in place. Empty groups stop there.
For hits the meter fetched the previously stored vector using the
proposed rank class and suffix. It regenerated the original syntax
from those levels using the current context base, prior activity,
quantization steps and coefficient limits. For literals it used the
current recovered levels. It verified every context ID and binary
decision as well as the dequantized coefficients and nonzero counts.
This covered **2,507,641 decisions across 247,818 groups**. The original
decoder also preserved the recorded displayed I420 SHA-256.

That verifies **syntax**, not a new arithmetic stream. The measured
decoder still received all original bins and updated its probability
model on all of them. A real alternative would need to reproduce those
updates for implied symbols. No such repacker was built after the stop.

## Where the estimated bytes went

Of 76,709 nonempty groups, 39,722 were mandatory hits and 36,987 were
literals. Only post-presence bins of hits receive a credit. The original
price is `8 × cursor advance + log2(range before / range after)`,
cross-checked against the sum of per-bin prices within every group.

| Change | Bits |
|:--|--:|
| Remove original hit payloads after presence | −249,810.18 |
| New flags on hits | +34,548.09 |
| New flags on literals | +28,463.83 |
| Rank classes | +136,411.31 |
| Raw low bits of ranks | +204,010 |
| Fixed profile allowance | +128 |
| **Net estimated change** | **+153,751.05** |

Even granting the old hit payloads for free with **no** charge for the
replacement would remove only 10.015% of the complete file. The charged
estimate adds the equivalent of 19,218.88 bytes. This free comparison
is a diagnostic for this fixed set of omissions, not a general limit
on dictionary methods.

For each nonempty group the estimated flag price uses binary
Krichevsky–Trofimov (KT) counts. For a hit, the index is
`k = floor(log2(rank + 1))` using a 13-class KT distribution, followed
by exactly `k` raw low bits of `rank + 1`. Each alphabet starts with
half a count per symbol, and each context is keyed by the exact
syntax base and temporal layer. Decisions use counts from previous
symbols only. All retained bins, literal payloads, framing, termination
and display costs remain in the complete-file baseline. The estimates
do not model new finite-precision rounding or a different context
trajectory.

## Verification

From this directory, with Python 3 and **no media**:

```sh
python3 -B check.py
python3 -B check.py --print
```

[The checker](check.py) recomputes [the result](results.json) from
[aggregate counters](stats.txt). It independently verifies KT prices
using the Dirichlet marginal likelihood of the counts. Each row contains
the syntax base, layer, total groups, hits, literals, total bin count,
omitted bin count, presence bits, old hit payload bits, retained literal
payload bits, new hit flags, new literal flags, new class bits, raw suffix
bits and 13 rank-class counts. The counts include no coefficient vectors,
pixels or per-group trace.

For direct reproduction use the exact private stream identified in
the protocol, with `codec/xcodec.cpp` and `codec/global_motion.h` at
commit `a831568528d468ca7ddc7b3b06fdf4c38bfbe7a9`. Keep the source
stream and decoded output outside the checkout.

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

Compare both hashes against the protocol. [Original run](run.json):
GCC 14.2, Xeon Platinum 8573C, CPU 3, nice 12, 768 MiB address-space
cap. The single instrumented decode took 8.944 seconds, peak RSS
36,368 KiB. This is not a speed measurement for a dictionary codec.
