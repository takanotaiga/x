# QMask: prespecified independent synthetic holdout

Frozen before fixture inspection or search, 2026-12-13 UTC. A broader
**Q=16 known-at-entry** check on new seeds, sizes and laws. Independent
samples, not an independent machine. No change to the solver or the
[initial campaign](QMASK_GATE.md). No timings for Q=1, no other CPU
campaign, no real input and no new default.

## Decision and workload

Keep all 42 original methods, declaration order, clocks, CPU 0,
GCC 14.2 flags, both vector widths and validation contracts. Include
every cost from unmodified raw XYZ input plus 16 simultaneous queries
to all 16 answers, before index destruction. Use the unchanged
[QMask](QMASK.md), no counters or dispatch: 512 seed sites, B=1,024,
refreshes at 8,192 and 65,536. No precomputed input bounds, amortization
over later calls or stored index. Keep the five fused controls (including
the scalar ablation), 24 repeated direct kernels, six SIMD kd-trees and
six non-kd indexes. Every index is rebuilt and its construction time is
included in the total. Every raw method still checks its inputs.

**Pass only if every primary group (0..7) meets both criteria:**

* The minimum wall median of the 41 alternatives is ≥1.25× the
  fixed QMask wall median (compare unrounded nanoseconds).
* In at least 5 of its 7 paired trials, QMask is strictly faster than
  **every** other method in that same trial. Ties are not wins.

Report the per-family and overall ratios, paired wins, wall and thread
CPU medians, all individual losses and hostile diagnostics, without
pooling groups or selecting a different solver after seeing results.

| Groups g | N | Ordered laws | Role |
|---|---:|---|---|
| 0..3 | 393,251 | broad, skew30, wideMix, slabPatch | primary |
| 4..7 | 1,310,751 | broad, skew30, wideMix, slabPatch | primary |
| 8..11 | 393,251 | offMix, air, ties, late | adverse diagnostics |

These N leave 3 and 15 sites after complete 16-lane packets. For g
ascending, t=0..6, seed = 10,000,019 + 131,071·g + 1,009·t.
Each case has a new site vector and 16 new queries. No overlap with the
initial campaign's seeds. A separate continuous MT19937-64(11,993,111)
shuffles a reset 42-method list each time via descending Fisher–Yates
and unsigned rejection sampling. As before, one word per 64-byte line
of a separate 128 MiB buffer is touched between calls; this does not
guarantee DRAM-cold pages. No warmups. Single bounded attempt: 84
fixtures, 3,528 timed calls, **56,448 exact answer checks**, at most
300 wall seconds for the whole campaign process. Stop on mismatch,
inconsistent evidence or timeout and leave a partial run unscored.
No restart, outlier removal, threshold tuning or extra run even on pass.

## Generators

`qmask_holdout.hpp` emits original-order interleaved records. U is the
top 30 bits of a fresh MT19937-64 word minus 2^29. All formulas use
integer arithmetic, signed division truncating toward zero, with
64-bit intermediate products/sums. No coordinate clipping.

* **broad, skew30** use the existing `micro::generate` / `stream::Data`
  laws. The frozen Data constructor consumes 48 words for centers.
  Broad samples all three coordinates across the signed 30-bit range;
  skew30 rescales a nonnegative 30-bit draw twice via v = floor(v²/2^30)
  then subtracts 2^29. Queries use the same law.
* **wideMix** draws 16 centers with independent coordinates 3U/4.
  Per record, draw a word: if zero modulo 20 sample three uniform U;
  otherwise choose center i by another word modulo 16, and independently
  add sum(six U)/2^(5+i mod 4) to each center coordinate. Even at the
  extremes (3/4+6/32)·2^29 < 2^29. Query draws follow all sites.
  **offMix** changes the queries to uniform.
* **slabPatch** sites have independent x=U,y=U and z=(x+y)/4+U/1024.
  After drawing the sites draw one shared patch center a=3U/4,b=3U/4.
  Each query has x=a+U/64,y=b+U/64, with the same height rule.
  **air** adds 2^25 to query z only. The sheet z magnitude even after
  lifting is at most 2^28 + 2^19 + 2^25 < 2^29. Patch x/y are also
  in bounds. This law changes spatial dependence, not the input format.
* **ties, late** use the original adverse generators: six equal-distance
  positions around identical origin queries, and a 65,536-site distant
  prefix before the useful suffix, respectively. Retain these cases even
  though they are known to admit every pair through the query masks.

## Before timing

Check the original [source manifest](qmask-freeze.sha256) and
[runner manifest](qmask-campaign.sha256) plus the separate holdout
freeze. Verify the unchanged method and timer bodies, actual compiled
widths, CPU model and affinity. A separate no-search preflight generates
the synthetic fixtures. Audit dimensions, signed bounds, and where
applicable patch offsets, tie radius and ordering directly on every
record, without using the solver's admission routine. A Python verifier
independently reconstructs all method slots, initial two-site fingerprints
for all 84 fixtures and checks the recorded extrema. The full fixture
fingerprint XORs each coordinate's low 32 bits in XYZ order into a running
64-bit value initially 14695981039346656037, multiplying modulo 2^64
by 1099511628211 after each XOR. It is for identity checking, not proof
of answers. The campaign regenerates and compares every bounds record
and fingerprint before use. Nothing computed in preflight is passed to
the measured methods. Independent exhaustive 128-bit oracle outside
the timer; compare each full (original ID, squared distance), never just
a digest. Condition each timed call after preparing fixtures and oracle.

## Reproduction

From `nearest_neighbor/oneshot/`, use a fresh directory on a matching
host. The first command performs **no search**. The last only checks
and summarizes existing records.

```sh
sh qmask_holdout.sh prepare independent-output
sh qmask_holdout.sh run independent-output
python3 -B qmask_holdout.py independent-output
```
