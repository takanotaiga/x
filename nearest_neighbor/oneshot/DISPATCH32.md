# Negative diagnostic: a fixed prefix could not pick the fastest scan

The [trusted-finite queue](TRUSTED32.md) lost ground when the
[reconstruction queries](MEASURED32_RESULT.md) moved away from the
measured surface. This **separate synthetic** diagnostic tested whether
a small timed pilot could detect the change. The prior reconstruction
was not accessed, rerun or used to tune thresholds. No default changed.

## Why the queue can slow down

On a continuous unit sphere with independent uniform surface sites,
a query at radius s has squared distance to a random site distributed
uniformly between (1−s)² and (1+s)²: the cosine of the angle to the
query direction is uniform on [−1,1]. For s=0 the distance is constant.
The expected minimum of n such squared distances is therefore

    (1−s)² + 4s/(n+1).

On the surface this falls to zero; elsewhere the limiting positive
gap can leave broad intervals on two axes. With fixed intervals and
independent fresh sites, a per-site joint admission probability p gives
probability 1−(1−p)¹⁶ that a 16-site chunk needs at least one third-axis
check. Even p≈4.24% fills half the chunks. More admitted sites mean
more scalar estimates and potentially scattered loads. These formulas
explain a mechanism, not an exact performance model: the actual prefix
reuses sites to choose axes and radius, binary32 values are rounded,
and real point ordering need not be random.

## Frozen rule

On native trusted-finite binary32 columns, compute a conservative radius
after the first 64 sites and choose the same two axes as Rivet. Tighten
the radius using the next 192 sites. Count 16-site prefix chunks
containing at least one point passing both intervals. For at least
8 active chunks out of 16, run the direct SIMD2048 scan. Otherwise run
Rivet. Both selected kernels rescan **all** sites and are unchanged;
the pilot never prunes a site. Selection cannot change the exact answer.

Charge the pilot on every path: 256 full estimates, 768 XYZ slots,
192 axis-choice rereads and 512 interval-test slots. That is 1,472
additional logical coordinate reads per call, even when selecting full.
The wrapper does not see the suffix, any cloud bounds, index or query
label before deciding. Both paths remain linear in input size.

## Small single-host smoke

65,537 sites per seed. Draw uniform vectors in the unit ball by rejection
and normalize them to obtain uniform surface sites. Independent queries:
on the sphere; in a solid ball of radius 0.9; or in a uniform direction
with radial distance uniform from 1.1 to 2. Positions are stored as
binary32. The [untimed work counts](dispatch32-work.txt) use seeds
1023719, 1130743 and 1280959, seven queries per family per seed.
The [timing smoke](dispatch32-smoke.txt) uses only 1023719, as specified
before running. The counts for that seed match exactly across both runs.

| Query | Chose full / 21 | Rivet second / third slots | Dispatch estimates | Rivet estimates |
|:--|--:|--:|--:|--:|
| Surface | 1 | 18.79% / 0.33% | 75,257 | 4,508 |
| Interior | 19 | 96.83% / 11.94% | 1,252,550 | 164,386 |
| Exterior | 13 | 91.72% / 4.67% | 875,220 | 64,306 |

Percentages are relative to 21 × 65,537 sites. Underlying kernel
`second` and `third` counts exclude the pilot; `prefix_slots` charges
it separately. `estimates` includes the pilot. `busy` is the total
number of active pilot chunks; `dense` counts calls dispatched to
full. Slots are logical counts, **not** measured DRAM traffic.

| Query | Pilot + selected µs | Rivet µs | Fastest other µs | Other / pilot | Pilot fastest / 7 |
|:--|--:|--:|:--|--:|--:|
| Surface | 24.488 | 17.677 | Rivet 17.677 | 0.722× | 1 |
| Interior | 30.597 | 68.570 | SIMD512 28.835 | 0.942× | 0 |
| Exterior | 30.906 | 62.180 | SIMD2048 28.892 | 0.935× | 0 |

Single CPU0, Xeon Platinum 8573C, native AVX-512, GCC 14.2.0
(`-O3 -std=c++20 -march=native -ffp-contract=off`). Randomized
per-query order, separate 128 MiB conditioning pass before every call
(not guaranteed cold). Times are medians of seven native-column first
calls including dispatch. All 15 trusted alternatives were scored,
including both queue ablations. All 1,008 untimed and 336 timed answers,
plus counter replays, matched the independent integer oracle. No
ambiguous comparisons occurred. No raw interleaved result is implied.

Dispatch roughly halved Rivet's exterior median but did more work,
lost to direct SIMD and regressed on the surface. A prefix cannot
distinguish two suffixes with different geometry but identical leading
sites. This evidence does not justify shipping the heuristic.
