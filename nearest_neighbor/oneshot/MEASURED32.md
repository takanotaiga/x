# Preregistered real-shape first-answer test (no tuning)

**Design only.** No score or decoded point count is implied. Use one
specific measured-object cloud and the existing exact kernels without
choosing a case or profile after observing it.

## Single source, pinned before retrieval

William T. Salter, Arjina Shrestha & Margaret M. Barbour (2020),
[3D photogrammetric reconstructions of individual chickpea plants](https://zenodo.org/records/4018242),
version-specific [DOI 10.5281/zenodo.4018242](https://doi.org/10.5281/zenodo.4018242),
[CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) per
[DataCite metadata](https://api.datacite.org/dois/10.5281/zenodo.4018242).
Use only `GenesisKalkee_G1s_Wk5_pointcloud.ply` (publisher display
9.2 MB, MD5 `8825022bab02c2fb85b004ba31b6ba97`). Do not fetch the
whole collection, any mesh or an alternative cloud. This is a cleaned,
scaled dense reconstruction of a plant from real turntable photographs,
**not raw LiDAR**. See the [acquisition and processing study](https://doi.org/10.1186/s13007-021-00795-6).

After review, retrieve that single object over HTTPS (10 MiB hard cap),
verify the publisher's MD5 for file identity and pin its SHA-256 and byte
size **before timing**. MD5 alone is not a security guarantee. Keep input,
coordinates and query vectors out of the repository and artifacts.
Publish only attribution, hashes, transformation notes and aggregate
results. No coordinates, query vectors, per-trial IDs, exact distances
or raw trial rows.

## Decoding and ground truth

* Strict FP, round-to-nearest, no contraction or fast-math. Accept PLY
  1.0 ASCII or binary, either byte order, scalar vertex records containing
  exactly one x, y, z each of type float32 or float64. Skip other declared
  scalar attributes, not rows. Reject nonempty other elements, malformed
  headers, premature EOF, inconsistent sizes, trailing non-whitespace
  bytes or non-finite coordinates. Validate all counts and lengths.
* Read binary IEEE coordinates in declared precision. Parse ASCII in
  declared precision with locale-independent nearest conversion. Narrow
  a finite binary64 once to nearest-even binary32; reject overflow or
  nonfinite results. This conversion is inside the reported decode cost,
  outside search. Exactness is **only for the resulting stored binary32
  values**, not the original higher-precision positions. No rescaling,
  centering, sorting or deduplication of the site
  sequence. Preserve signed zeros, but treat both as equal in membership
  tests. Keep source vertex ordinal as the zero-based original ID.
* Require 30,021 to 1,000,000 input vertices and strictly positive extent
  on each axis. Stop and report if the pinned file or these requirements
  fail. Do not substitute another specimen or change thresholds.
* Use the same retained sites and query vectors for every method and
  machine. Publish SHA-256 of the concatenated retained X, Y, Z columns
  (each word little-endian binary32 bits) and of the query XYZ triples in
  family, seed, trial order. Stop on any provenance, hash or answer
  disagreement.

## Exactly 63 fresh queries

Families in order: **heldout**, **box**, **exterior**. In each, use seeds
482137, 625871, 906023 in that order, seven trials t=0..6 each. For
family f=0,1,2 and seed s start a separate `std::mt19937_64` seeded
with `s + (uint64_t(f+1)<<32)`. Use U=(top 24 bits of next output +
0.5)·2⁻²⁴. All generation arithmetic uses binary64 in the order written
and each coordinate rounds once to binary32. No implementation-defined
real distributions. Reject duplicate query coordinates globally. Allow
at most 4,096 attempts per trial; otherwise abort, not resample the case.

1. **Heldout (measured sites)**: draw a source ordinal from all N rows
   by unsigned rejection sampling (discard 64-bit r below 2⁶⁴ mod N;
   otherwise use r mod N). Accept only an XYZ tuple occurring exactly once
   in the original cloud and not previously selected. Remove these 21
   ordinals from the reference **for all families**, retaining every other
   row and duplicate in source order. Preserve the rank-to-original-ID map.
2. **Box (on-bounds volume)**: compute coordinatewise extrema lo, hi of
   the retained cloud in binary64. Draw independent U in X,Y,Z order;
   use lo + (hi−lo)·U per axis. Reject after rounding if outside the
   closed reference bounds or equal to **any** original measured site.
3. **Exterior (off-surface)**: start each attempt with three box draws
   in the same order. Let j=7·seed_index+t (zero-based seed index),
   face=j mod 6, axis=floor(face/2), and S=max(hi−lo) across the three
   axes. Draw one more U. Replace that axis by lo−S·(0.05+0.20·U) for
   even faces, hi+S·(0.05+0.20·U) for odd faces. Require finite results,
   that coordinate strictly outside its chosen face after rounding, both
   other coordinates in bounds and no match to any original site.

These are independent generator streams, not a claim of independent
geometric datasets. Only the first family comprises directly held-out
positions. Report each family separately. Do not drop unfavorable queries.

## What the clock includes

Report separately (1) acquisition and checksum verification, (2) local
file read into memory, (3) PLY decode and finite validation into ordered
binary32 triples, (4) query construction, held-out removal, ID mapping
and other benchmark preparation, and (5) allocation and full deinterleave
of the retained triples into three contiguous columns. Record wall times
and byte counts for the one-off phases. The search timer starts only with
these columns **already present**. Do not label it file-to-answer latency
or raw interleaved AoS latency. In particular the trusted contract relies
on the separately disclosed finite decode, not an uncharged claimed
speedup over checked validation.

Only one thread, pinned to a single logical CPU. Record host, affinity,
compiler/flags and ISA. Use the same executable, input arrays and query
for all methods. Per query shuffle the 26 existing methods by Fisher–Yates
using a separate `std::mt19937_64(570041)` order stream (advance across
trials, start each shuffle from the two method lists in source order;
draw unbiased indices by the integer rule above). Before each call touch
a separate 128 MiB conditioning buffer, not a guarantee of cold cache.
Time the entire first native-column call including its exact result and
all checks required by that API. No index or persistent query state.
After **all** methods on that trial, replay counters and compare every
answer (all nine distance words and the winning site ID) with the
independent 18-limb schoolbook oracle. Require nonzero winning distance.
The timing API returns retained rank; translate it to the original vertex
ID for verification outside the timer; publish neither ID. The monotone map preserves tie order.

## Scoring, fixed before observing results

* [Checked binary32](BINARY32.md): fixed **gate**, all 8 exact direct
  controls and both gate ablations (11 methods). Every timed method checks
  the input itself. Report against the best direct and best of all 10.
* [Trusted finite](TRUSTED32.md): fixed **rivet**, all 12 trusted direct
  controls, fixed-axis and branched queue ablations (15 methods).
  Report against best direct and best of all 14, and against each queue
  ablation explicitly. No checked-versus-trusted rankings.
* For each host, contract, family and seed use seven paired first-answer
  wall times. Divide the smallest control median by the fixed candidate
  median. Show the paired trials beating all applicable controls, CPU
  time, full estimates, ambiguous comparisons, exact distances and for
  trusted scans logical secondary/tertiary slots. Keep all losses and
  all seed groups. No adding or removing implementations, query retries
  based on answers, host pooling or claims of generality from one plant.

## Recorder and review gates

The recorder accepts local bytes only; it does not download data. From
`nearest_neighbor/oneshot/` on Linux x86 with AVX2 or AVX-512:

```sh
g++ -std=c++20 -O3 -march=native -ffp-contract=off -Wall -Wextra measured32.cpp -o measured32
./measured32 --self-test
```

The self-test generates synthetic ASCII, little- and big-endian PLY in
memory. It checks parsing, SHA-256, duplicate handling, stable splitting,
hash agreement and error paths. It does **not** run or time searches.

Only after reviewing the design, obtain the one specified local PLY and
record its HTTPS transfer time. Then inspect it without timing searches:

```sh
python3 -B measured32.py inspect "$PLY" inspection --download-seconds "$SECONDS_TAKEN"
```

Review the three SHA-256 pins and metadata in `inspection/manifest.json`
before any benchmark. The next command is a **separate** step, not part
of inspection. Only after approval, use an assigned logical CPU:

```sh
taskset -c 0 python3 -B measured32.py record "$PLY" recorded --pins inspection/manifest.json
```

Record host model, compiler version and build flags with the results.
The driver checks both MD5 and SHA-256 over the local input and passes
those same bytes to the recorder. The recorder verifies source, column
and query hashes before enabling any timings. Any mismatch aborts.
No per-trial rows are written. In `aggregates.csv`, wall and CPU times
are medians in nanoseconds, counts are sums over all seven answers;
secondary/tertiary values are logical slots rather than measured bus
traffic. File read/hash, decode including narrowing and finite checks,
split and column construction are separate one-off timings; they do not
include process startup, IPC or canonical output hashing. No generated
measurement is a claim of total file-to-answer speed.
