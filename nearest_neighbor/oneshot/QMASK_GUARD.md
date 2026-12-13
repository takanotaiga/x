# Charged QMask failover: optional work-only prototype

**No timing here.** This separate AVX-512F header accepts ordinary,
original-order signed 30-bit XYZ and **16 queries known at entry**.
The [two previous experiments](QMASK_HOLDOUT.md), original QMask,
original tile4 and default configuration are unchanged. This is not a
single-query result.

```cpp
#include "qmask_guard.hpp"
using namespace xnn;
std::vector<Point> sites;
micro::guard::Request q{};
auto switched = micro::guard::failover(sites, q);
auto control  = micro::guard::dense_safe(sites, q);
```

Both return 16 `Hit` values, with squared distance then smallest original
ID breaking ties and the usual empty-set sentinel. Both validate all
queries and check every input site in successful calls, even after a
zero-distance answer. Optional third argument `Trace*` records work,
reset per call. Trace data are for diagnosis, not required for dispatch.

## The standalone control

The former strongest primary comparator, tile4, can expand all four
sites in each of 16 folded stripes for each query in a dense 64-site
group. Switching to the unchanged tile4 is not necessarily a rescue:
in the earlier 393,251-site tie case it took 11.93 ms vs QMask 11.33 ms,
while an exhaustive AVX-512 alternative took 2.38 ms. Those were
**old baselines**, not measurements of the new solver.

Dense-safe starts at the same checked 32-site seed and uses the same
2,048-site tiles, 64-site groups, per-query radius, checked once per
tile and original-order IDs. A query/site pair capable of improving or
tying the incumbent is inside its closed cube, hence its stripe passes.
The fold can add cross-site combinations, never remove a necessary one.
With k surviving stripes:

* If 4k ≤ 8, evaluate the original 4k sites as scalars.
* Otherwise, evaluate **all 64** sites with eight vectors of eight
  signed 64-bit squared distances. This threshold uses vector width
  and is fixed before timing; it is not an empirical cost equivalence.

The dense path subtracts the rotating XYZ query in 32-bit lanes, then
uses signed 32×32→64 multiplies on even lanes after selecting the
coordinates for two consecutive groups of eight. Signed-30-bit inputs
give absolute differences ≤2^30−1 and total distance <2^62. For each
16-site packet compare the minimum of its two vector halves, using the
first winning bit of the concatenated masks to retain the smallest ID.
An equal-distance packet cannot help if the earlier winner's ID is
already below its base. All accepted candidates use global ID and
`Hit::offer`; the sparse stripe order need not be increasing.

The two branches give the same group-end minimum as unmodified tile4:
extra evaluated sites outside the mask cannot beat or tie the original
incumbent. Consequently they also give identical masks in subsequent
groups. Each dense switch adds at most 64−12 = **52 lane distances**
relative to the unmodified scalar expansion, at most 64/12 times as
many for those groups. More lane distances need not mean more time,
and neither is a bound on elapsed time.

## Charged switch, no second scan of the prefix

Failover starts exactly as [QMask](QMASK.md): 512 seed sites, then up
to three 1,024-bin maps. For each nonempty 16-site packet or short
terminal packet, charge the number A of surviving **query/site pairs**
actually refined, not just the number of live sites. Let e be the end
offset (exclusive), and b the previous nonempty end, initially 512.

```text
D = max(0, D − (e − b)) + A     # initially zero
b = e
if D > 1024: latch permanently
```

Empty packets earn credit through the offset difference. The rate is
one scalar refinement per site and burst capacity is one 64×16 group.
A tie at 1,024 does not fire. No debt reset at map refresh. Once latched,
finish screening through the first end i ≥ e with i ≡ 32 mod 64. Even
empty packets must honor this boundary. If i ≥ N, simply finish at EOF.
Otherwise retain all 16 exact prefix answers, **without** reseeding or
re-reading any prefix site, then enter the checked dense-safe loop at i.
No later return to the map is permitted.

The prefix winners are exact by QMask's conservative masks and explicit
distance/ID comparisons. At i, clean dense-safe has finished exactly
the same prefix. The switched path checks only the unprocessed part of
the current tile, ending at the same original tile endpoint. Thus both
have identical initial group incumbents, group boundaries, masks and
endpoints through the suffix, including the final 0..63-site scalar
tail. Validation may occur in a different partition but there is
exactly one admission of each original record per successful call.
This does not mean only one physical load: tiles are read again by
different queries and a site can be reread while refining a mask.
Invalid input throws; neither solver returns a partial answer.

### Work budget

For T sites screened after the 512-site seed, total map refinements
satisfy **ΣA ≤ T + 2,048**. Before a latch the bound is T+1,024,
by the debt recurrence. At the first crossing the packet adds at most
256 refinements. A full packet ends on a multiple of 16, hence at most
three more packets (768 pairs) can precede the aligned handoff.
If the trigger itself is a short packet, A ≤ 240 and there is no more
input. If the array ends during alignment, its short packet fits in
the same three-packet allowance. A fully dense run from the seed latches
at end 592 (five full packets) and transfers at 608 if any suffix exists.

Compared with a standalone **dense-safe** scan, an upper bound on extra
work before the identical suffix is 8,192 + T + 2,048 scalar norms,
3T logical table reads, up to three tiny map builds, packet checks,
pair accounting and one partial-tile re-entry (including at most 16
extra envelope setups). No extra vector norms are required. The bound
charges the whole bitmap prefix without subtracting work saved in the
clean scan. It does **not** promise less memory traffic or a time limit.
Gathers, branch cost, register spills, cache misses and the loss of an
efficient sparse path after a brief burst can dominate.

## Untimed findings

[Full counts](qmask_guard_work.csv), using the same synthetic seed
3,866,117 and N=131,089 as the **untimed** QMask checks. These are
numbers of complete distances. `dense` is the standalone control,
`guard` includes all its seed, screening and fallback costs.

| Law | Original QMask | Dense scalar / SIMD lanes | Guard scalar / SIMD lanes | Trigger → transfer |
|---|---:|---:|---:|---|
| Uniform | 8,892 | 7,452 / 8,384 | 8,892 / 0 | none |
| Clustered | 9,615 | 2,740 / 896 | 9,615 / 0 | none |
| Quartic skew | 8,875 | 6,860 / 4,992 | 8,875 / 0 | none |
| Off-distribution | 12,253 | 7,604 / 45,632 | 12,253 / 0 | none |
| Ties | 2,097,424 | 1,296 / 2,096,128 | 10,512 / 2,086,912 | 592 → 608 |
| Late | 2,097,424 | 6,836 / 1,055,360 | 16,052 / 1,046,144 | 592 → 608 |

The three primary rows had max debt 5. Their exact distances did not
change, but the guard adds bookkeeping. The tie case still computes
**every** distance. Both dense cases reduce the number of scalar norms
sharply, yet the standalone dense-safe control still needs fewer scalar
norms. On the separate 8,193-site brief burst the guard commits to the
suffix scan even though no later full group needs the dense branch:
10,000 scalar distances vs QMask 9,472. A win is not guaranteed.

## Reproduce the work checks

From `nearest_neighbor/oneshot/`, CPU 0, GCC 14.2 on Linux x86-64 with
AVX-512F. No timer or live data in the test driver:

```sh
sha256sum -c qmask-freeze.sha256
sha256sum -c qmask-guard.sha256
flags='-std=c++20 -O3 -march=native -ffp-contract=off -Wall -Wextra -Werror -I..'
taskset -c 0 g++ $flags -DXNN_STREAM8 qmask_guard_work.cpp -o /tmp/qmask-guard
taskset -c 0 /tmp/qmask-guard > /tmp/qmask-guard.csv
cmp /tmp/qmask-guard.csv qmask_guard_work.csv
```

Native, UBSan and ASan+UBSan runs agreed on every row. The latter two
used `-O2 -fno-sanitize-recover=all` in place of `-O3`, without the
optional stream8 macro. For ASan, `ASAN_OPTIONS=detect_leaks=0` in this
traced environment; no leak-check claim. Each passed 629 cases, 434
handoff-prefix and suffix equivalence checks, 890 expected invalid-input
rejections, 49 short terminal triggers and all four packet alignments.
The tests use a 128-bit exhaustive oracle, an independent packet-by-packet
debt calculation (including empty packets), exact prefix comparisons,
clean-scan suffix work subtraction, every dense winner position, all
stripe counts, partial-group/tile boundaries, refresh crossings, sparse
packets after pressure and invalid tails after exact zero.

The [future gate](QMASK_GUARD_GATE.md) is only a proposal. Its fresh
generator has not been used to time or select variants.
