# QMask: a small batch known at entry, arbitrary site order

**Untimed synthetic prototype. Not a first-answer speedup.** Accept one
ordinary interleaved vector of XYZ sites and 16 queries already available
at entry. Return 16 independent exact answers in the same query order.
For example, correspondences for a small set of landmarks might be known
together. We cannot assume that a second request is coming when the
caller has only one. There is no batching latency hidden in this contract.

```cpp
#include "qmask.hpp"
using namespace xnn;
std::vector<Point> sites = /* original, unpadded records */ {};
micro::Queries<16> queries{};
auto hits = micro::qmask(sites, queries);  // hits[j] has d2 and id
```

The template accepts 1..16 queries. Site count is at most 2^29. Each
coordinate is an int32 in the **signed 30-bit** domain [-2^29, 2^29-1].
A failed range check throws, including a bad site after a zero-distance
match, a bad last record and an invalid query against an empty vector.
On empty input a valid query returns the usual default `Hit` sentinel
(no site). Inputs remain unmodified. This adds no default dispatch.

## What is built, and why it is safe

1. Check the queries and admit the first min(512,N) sites, computing
   every initial distance. Before site 512, 8192 and 65536, if present,
   build a small index **over the query incumbents**, not the sites.
   No data bounds, preexisting sort, particular scan order of the
   producer, or geometric metadata are needed.
2. For an incumbent with exact squared distance D, set
   R = min(2^30-1, floor(sqrt(D))). The shared radius routine uses a
   floating estimate corrected by integer comparisons in both directions.
   Each difference is at most 2^30-1 in magnitude; 3(2^30-1)^2 < 2^62,
   so accumulation and the radius correction fit signed 64-bit. The
   radius cap cannot exclude a site. Clip [q-R,q+R] to the legal domain
   on each axis using 64-bit arithmetic. A pair beating **or tying** D
   must lie in all three closed intervals. Between builds, incumbents
   only decrease, so a stale cube can admit excess work but cannot miss
   an improvement or a lower-ID tie.
3. Per axis let L and H be the min and max of the clipped intervals,
   B=1024 and k=bit_width(floor((H-L)/(B-2))). With C++20 signed
   right shift, map v to clamp(1 + ((v-L) >> k), 0, B-1).
   This map is monotone, v-L fits signed 32-bit and 0 <= k <= 21.
   Because (H-L) < (B-2)·2^k, interval endpoints always map into
   1..B-2. Even if L=H, k=0 is valid. For each query bit XOR once
   at its first bin and once **one past** its last. Inclusive prefix
   XOR now marks exactly the bin range of each interval; the two
   sentinel bins stay empty. Interior bins have width 2^k and can
   admit at most 2^k-1 extra lattice positions on each side of a
   given interval, before accounting for stale incumbents.
4. Each subsequent site gathers one mask per axis and intersects all
   three. For each surviving query bit, offer its exact squared
   distance and original site ID, breaking ties by smallest ID. Never
   reuse the first set bit as an answer. On AVX-512F the checked
   packet contains exactly 16 original interleaved records. The
   deinterleaving permutations and three gathers operate in registers;
   the scalar remainder and portable path use identical bins. Biasing
   every 32-bit lane by 2^29 modulo 2^32 and testing the upper two bits
   checks exactly the specified signed range. Validation precedes
   lookup/refinement even for records that would be filtered.

This is related to the established use of bit-vector intersection for
[multidimensional range matching](https://conferences.sigcomm.org/sigcomm/1998/tp/abs_17.html).
The application here is to replace a small batch of live nearest-site
cubes with an outward approximation for part of a scan. No claim of
being the first bit-vector algorithm, or of beating asymptotic lower bounds.

## Cost and limits

Write P=min(512,N), J the number of builds (0..3), Q the number of
queries and S the number of surviving suffix pairs. On fixed-width
integers work is O(Q + N + P·Q + 3J(B+Q) + S), where S can equal
(N-P)·Q. The mask payload is 3×1024×4 = 12,288 bytes. The aligned map
object including axes fits 12,352 bytes; extra scratch is bounded by
Q-sized endpoint/radius arrays, 16 temporary lane flags and registers,
plus the returned hits. No site-sized allocation. The size assertion
is **not** a measurement of machine stack usage.

Every valid call must inspect all N original records (12N input bytes).
QMask adds 3(N-P) logical four-byte mask reads plus setup. These table
accesses can hit cache; they are not measured DRAM traffic. A tiled
competitor can similarly reuse a tile from cache. Inspecting fewer
query/site combinations does not imply fewer instructions, fewer bytes
at all cache levels or a speedup. For a single arbitrary query an unseen
record can change the answer; checking every coordinate remains mandatory
even after distance zero. This experiment does not remove that Ω(N) term.

## Reproduce the untimed checks

From `nearest_neighbor/oneshot/`, with GCC 14.2 and C++20. The simple
independent oracle uses GCC's 128-bit integer extension. On the recorded
x86-64 host with AVX-512F, run:

```sh
sha256sum -c qmask-freeze.sha256
flags='-std=c++20 -O3 -Wall -Wextra -Werror -ffp-contract=off -I..'
g++ $flags -march=native qmask_work.cpp -o /tmp/qmask-native
/tmp/qmask-native > /tmp/qmask-native.csv
cmp /tmp/qmask-native.csv qmask_work.csv
g++ $flags -march=x86-64 qmask_work.cpp -o /tmp/qmask-portable
/tmp/qmask-portable > /tmp/qmask-portable.csv
grep -Ev ',(across|tile1|tile4),' qmask_work.csv | cmp /tmp/qmask-portable.csv -
```

No clock in the driver. The native run checked 226 valid cases with
2,712 method invocations (with and without counters), 1,326 expected
rejections including the oracle and 127,488 bin/corner checks. Portable
x86-64 had the same valid cases and geometric checks, 1,356 method
invocations and 714 rejections. The three AVX-512-only controls drop
out of portable builds. Native UBSan at `-O2 -fsanitize=undefined
-fno-sanitize-recover=all` agreed on every output row.
AddressSanitizer plus UBSan (`-O2 -fsanitize=address,undefined
-fno-sanitize-recover=all`) also matched both builds with
`ASAN_OPTIONS=detect_leaks=0`. The original portable run completed the
case checks, then LeakSanitizer reported a fatal error in the traced
environment. No leak-check claim.

The [complete counters](qmask_work.csv) use seed 3866117, N=131,089.
The independent forward exhaustive oracle evaluates differences and sums
in 128 bits and takes the first minimum; every tested result is checked
for **both** squared distance and site ID. Tests include all AVX-512
lanes, seed and rebuild boundaries, bad signed range, missing inputs,
distribution shifts, distance-zero duplicates, extreme coordinates,
sub-bin ties, and every clipped corner of randomized query cubes.

## Work, including unfavorable cases

The direct alternatives validate the input once per batch. `partial`
stops accumulating when a partial norm exceeds the best. `tile1` and
`tile4` use 2,048-site L1-sized tiles, the ordinary 32-site seed,
updated individual cubes and one or four packed groups of 16 sites.
The latter folds four packets together and expands surviving stripes.
`across` broadcasts each site against up to 16 SIMD query cubes,
refreshing a cube on every improvement. `plain-map` is the scalar
QMask ablation. No warm state. These counters show **complete distances**,
not total cost; the partial method also computes partial sums.

| Q=16 panel | QMask | partial | tile1 | tile4 | across |
|---|---:|---:|---:|---:|---:|
| uniform | 8,892 | 2,508 | 764 | 10,124 | 742 |
| 95% clusters, 5% uniform | 9,615 | 1,152 | 790 | 3,012 | 769 |
| quartic skew | 8,875 | 2,991 | 782 | 8,136 | 763 |
| off: clustered sites, uniform queries | 12,253 | 4,101 | 2,007 | 26,540 | 1,979 |
| ties: six equidistant positions | 2,097,424 | 2,097,424 | 2,097,424 | 2,097,424 | 2,097,424 |
| late: 65,536 distant sites first | 2,097,424 | 1,050,645 | 1,049,091 | 1,057,476 | 1,048,882 |

For each row QMask starts with 8,192 full distances and does 391,731
logical table lookups instead of roughly 2.097M logical cube-pair tests
in a tiled or transposed scan. But the transposed method already tests
up to 16 cubes in a SIMD instruction sequence, and computes **fewer**
full distances in every primary case. Delaying useful records past
the final rebuild defeats all suffix filtering in the late case.

The Q=1/4 diagnostics are separate, with **the same 391,731 lookups**
each. At Q=1 (uniform/clustered/skew), QMask computes 541/544/570
complete distances vs 49/43/48 across; Q=4 computes 2,191/2,298/2,232
vs 183/198/181. These counts motivate restricting the proposed experiment
to the [known-16 batch gate](QMASK_GATE.md), not claiming a single-call win.
