# Q=1: ticketed scans vs static halves

**Rejected.** With one caller and a ready second worker, taking tiles
on demand beat the same scan on fixed halves in 12/12 seed groups
(geometric mean 1.100×). It beat the strongest control in just 2/12.
With cold launch it beat the strongest in 0/12. No default change.

Unlike [one contiguous shard per worker](../PARALLEL.md), either
lane may keep claiming tiles while the other is starting up or delayed.
The caller actually finished the entire search before the worker
claimed a site on two of 84 cold calls. Both times startup and join
were still paid. This is a scheduling experiment, **not** an escape
from the [linear inspection bound](../RAW_LIMITS.md).

## Opt-in C++20 API

```cpp
#include "tickets/tickets.hpp"
// points: std::vector<xnn::Point>, query: xnn::Point
auto first = xnn::tickets::launch(points, query); // creates + joins one worker
xnn::tickets::Pool pair;                         // ready, parked worker
auto next = pair.nearest(points, query);          // independent checked call
```

One owner, one outstanding call. Keep the borrowed input immutable for
the duration. No service, cached points or index. A pool must not be
destroyed while running. The optional last argument points to two
`uint32_t` counts (caller and worker records, on success).
The public header also works without SIMD; the benchmark needs extra
instructions listed in the [frozen protocol](protocol.md).

* A relaxed atomic counter assigns disjoint 16,384-site ranges,
  shortening only the last one. At most 2²⁹ sites plus two exhausted
  claims are far below cursor wrap. Each worker carries its own minimum
  across claims, **not** one prefix seed per tile. It evaluates the
  initial seed, alignment peel and scalar tail exactly. The vector
  [XYZ envelope](../one_shot.hpp) can only discard sites strictly
  outside the incumbent's closed cube; unlike stripe folding it checks
  each XYZ triple of the block together. Surviving exact distances use
  signed 64 bits; 3(2³⁰−1)² fits. Every block contributes to validation,
  even after zero. Invalid coordinates are rejected; no sentinel or
  candidate on a failing call becomes the next call's initial state.
* Local IDs always include each tile's global offset. Lexicographic
  minimum on (distance², ID) is associative and commutative, so the
  final merge is independent of assignment order. A lane with no sites
  contributes the empty sentinel. The counter is only an allocator:
  worker completion via semaphore or join publishes results and errors.
  Both lanes finish before an exception returns to the caller.
* Total work Θ(N) for fixed width and two lanes, constant extra state
  plus stacks. No promise of balanced assignments or CPU scaling.
  Faster than building the tested indexes here does **not** imply
  faster reusable queries.

## Results

AMD EPYC 9V74 virtual CPU, logical affinity {5,6} shared by both lanes,
GCC 14.2.0. Three seeds, seven paired rounds each. Candidate time is
the median of seed medians. Other columns are geometric means of
within-seed control / candidate median wall times; >1 favors tickets.
“Best” is the minimum of 64 control medians; “direct 2” is the best
of 14 direct kernels × two parallel schedules; “serial” is the best
of 20 single-thread methods. “Index” is the best of two-shard kd256,
compact24 and flat8 including both fresh builds and the first answer.
“Halves” fixes the schedule but retains the candidate kernel. Wins
are against all 64 simultaneously, first by seed, then by paired trial.

| Worker | N | Law | µs | Best | Direct 2 | Serial | Index | Halves | Wins /3 | Wins /21 |
|:--|--:|:--|--:|--:|--:|--:|--:|--:|--:|--:|
| Cold | 262147 | uniform | 199.07 | 0.565 | 0.954 | 0.565 | 21.68 | 1.051 | 0 | 0 |
| Cold | 262147 | skew | 199.15 | 0.524 | 0.901 | 0.524 | 20.65 | 1.029 | 0 | 0 |
| Cold | 1000003 | uniform | 422.18 | 0.900 | 0.970 | 0.947 | 36.84 | 1.004 | 0 | 0 |
| Cold | 1000003 | skew | 429.51 | 0.885 | 0.937 | 0.916 | 41.17 | 1.017 | 0 | 1 |
| Ready | 262147 | uniform | 113.63 | 0.841 | 0.864 | 0.982 | 30.08 | 1.105 | 0 | 0 |
| Ready | 262147 | skew | 103.73 | 0.941 | 0.949 | 1.112 | 39.88 | 1.137 | 0 | 3 |
| Ready | 1000003 | uniform | 369.75 | 0.987 | 0.987 | 1.286 | 43.43 | 1.099 | 1 | 3 |
| Ready | 1000003 | skew | 357.36 | 0.962 | 0.985 | 1.225 | 53.58 | 1.062 | 1 | 2 |

Ready setup and shutdown medians were 171.18 and 84.89 µs, **not**
included in ready calls. Even in that regime, the geometric means against
the best controls failed the gate. The 24 seed groups share
seeds across size, law and regime. They are not independent replications.
This is one virtual host, no frequency or memory-bus measurements;
input cache-line flushing differs from earlier eviction sweeps.

## Reproduce a new campaign

[Aggregate results](SUMMARY.txt) include per-size and distribution
summaries, setup times, and construction times. The per-query records
and CSVs are not included. The frozen source hashes, public synthetic
seeds, and code for measurement and aggregation are provided.

To generate a **new**, separate campaign using the published seeds
(change CPU numbers for your host; don't pool with these results):

```sh
d=$(mktemp -d)
sha256sum -c tickets/freeze.sha256
sh tickets/build.sh "$d/build"
taskset -c 5,6 python3 -B tickets/run.py "$d/build/bench" tickets/seeds.json "$d/raw"
python3 -B tickets/report.py "$d" --from-csv "$d/raw"
```

On this host the portable, AVX2 and native API checks each passed
1,413 valid calls and 150 expected rejections. The native check also
passed ASan/UBSan (`-O1 -fsanitize=address,undefined
-fno-sanitize-recover=all -fno-omit-frame-pointer -no-pie`, leak check
disabled). The harness checked 650 valid cases and 520 rejections
covering all methods, plus exact exhaustive answers at every timing.
Only the control front ends in the temporary build directory substitute
span parameters for vector parameters; no packed input is supplied.
