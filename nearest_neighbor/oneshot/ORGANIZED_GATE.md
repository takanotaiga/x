# Proposed synthetic timing gate for JointRing

**Protocol only.** Do not confuse this with the previous [untimed
work-count experiment](ORGANIZED.md), or with exact search over
unrestricted arbitrary raw points. No real camera data or downloading
is involved.

## Freeze before the first timing

* One fresh 320×240 dense frame per depth law, f=280, cx=160, cy=120,
  ε=140, near/far 4096/8192. Use the integer generator and sample
  order in `organized_work.cpp`, replacing frame seed base 1647113
  by 2178841 and query base 2027659 by 2359421. Keep both laws,
  all four query families and seven trials per family. Uniform and
  quartic refer to depth only, not a uniform XYZ volume. Do not
  inject holes into the speed test: repository controls treat
  all-zero points as regular sites, not missing samples.
* Use the exact same 12-byte interleaved array, integer query, source
  IDs and camera parameters for every applicable method. Generate
  and verify the synthetic fixtures outside timing. No index or
  per-frame geometric bounds can be saved between calls. No sorting.
* GCC 14.2, native AVX-512 with a separately compiled AVX2-width object,
  logical CPU 0 on the existing x86-64 host. One timing campaign only.
  Shuffle all methods for each trial with a continuing mt19937_64
  stream seeded 2421479. Condition each call by touching a separate
  128 MiB buffer, not a guaranteed cold start. Record wall and CPU
  times. For indexes report construction separately as well as
  first-answer total from the raw vector, stopping before destruction.

## Separate comparisons

1. **Trusted organized**: fixed JointRing against `rings`, `window`,
   `planes` and `dual`. Each assumes the same producer guarantee,
   still checks query and shape, and has the same optional access to
   metadata. Score against the strongest group median and separately
   against `rings`. Also report the direct trusted full-distance
   AVX-512 scan (raw and 256-site prefetch, no signed-range validation)
   under the same known-valid premise.
2. **Checked organized**: fixed JointRing and single-face rings with
   independent full geometry admission charged inside **each** call.
   Include a scan that performs the same admission plus trusted full
   distances. This answers a different question than trusted speed.
3. **Unstructured context**: the [16 cross-ISA raw kernels](CROSS.md),
   plus the [six SIMD kd leaf sizes, three BVHs and two exact grids](README.md)
   constructed anew for every first answer. Preserve their native
   validation, report the best direct and best build-plus-query totals
   separately. These are reference costs on the same dense raster.
   A method relying on camera guarantees cannot be a replacement for
   their arbitrary-order contract.

Each method must match the unsigned-128 exhaustive oracle on every query.
Stop on any inconsistency. Report all eight depth × query groups, exact
wall/CPU medians and number of paired wins against every applicable
control. A group ratio is the fastest control median divided by the
prespecified candidate median. No claim based on skipped admission
versus a checked competitor, query-only index timings, or selecting a
different candidate on each case.

**Decision:** consider a larger synthetic replication only if the trusted
candidate beats the fastest trusted direct scan by ≥2× in all eight
groups, beats single-face rings by ≥1.20× on both corner groups,
and remains within 10% of single-face rings in the other six groups.
Otherwise preserve the negative/partial evidence and stop this route.
