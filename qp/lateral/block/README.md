# Block path: solving crowded active sets without a stock restart

The [archived Reverse solver](../reverse/README.md) was fast on sparse
contacts but needed a full stock restart on every crowded frame. The
new opt-in hybrid removed those restarts on this replay: **0/5,200**
versus **2,964/5,200** for archived Reverse. Both passed every independent
check. A separate tight-rate smoke case still needs a restart.

[Plan](PLAN.md) · [Header](block.hpp) · [Generator and replay](bench.py)
· [All 130 cells](result.json) · [Offline scorer](rank.py)

## Dense input to verified output

Microseconds, **p50 / p95**. All numbers in these tables are from one
run on the same machine. Each cell includes 40 ordered frames repeated
13 times from empty; these are 40 distinct problems, not 520 independent
samples. The five archived sequences are development data. Moving18,
density, ladder, mixed and churn are new instances from a frozen replay.

### Crowded repair and new scenarios

| Sequence | Hybrid | Archived Reverse | Stock xqp | Best eligible control | Speedup p50 / p95 |
|---|---:|---:|---:|---:|---:|
| crowded, known | 6.16 / 29.42 | 567.82 / 1027.20 | 531.55 / 970.91 | 46.84 / 128.45 | 7.61× / 4.37× |
| moving18 | 6.41 / 10.43 | 525.05 / 1112.29 | 489.16 / 934.77 | 39.22 / 122.97 | 6.12× / 11.79× |
| density | 6.17 / 16.90 | 194.88 / 878.78 | 171.87 / 837.51 | 38.88 / 105.57 | 6.30× / 6.25× |
| ladder | 2.41 / 25.91 | 197.09 / 440.43 | 159.93 / 512.81 | 47.65 / 119.47 | 19.74× / 4.61× |
| mixed | 3.33 / 39.84 | 630.17 / 999.42 | 579.69 / 982.19 | 46.68 / 136.54 | 14.04× / 3.43× |
| churn, diagnostic | 18.39 / 71.65 | 308.56 / 1012.80 | 224.05 / 928.64 | 65.19 / 172.41 | 3.55× / 2.41× |

Best control minimizes each statistic separately over the eligible
subset of 12 alternatives. Here the winner was dense HPIPM SPEED 1e−9,
except churn p95, won by SPEED with 1e−12 complementarity. The known
repair and all four preregistered new replication cases cleared 1.5×
median and 1.25× tail speedups with no full fallback. Ratios use
unrounded values. The diagnostic stress is not part of that decision.

The largest median gains depend on support persistence: ladder and mixed
retain contact topology for four frames at a time, although P, q and the
active difference bounds change. With new topology every frame (churn)
the median win is much smaller. Median **first-frame** hybrid costs in
table order were 60.99, 59.97, 14.26, 59.18, 62.23 and 67.89 µs.
Inclusive means were 10.11, 10.27, 8.46, 8.60, 12.62 and 26.64 µs.
These are reuse results, not promises about cold-start latency.

### Sparse regression screen

| Known sequence | Hybrid | Archived Reverse | Stock xqp |
|---|---:|---:|---:|
| sweep | 4.90 / 8.00 | 4.92 / 8.34 | 132.31 / 396.89 |
| switch | 4.95 / 7.64 | 4.86 / 6.69 | 142.98 / 348.55 |
| bend | 4.92 / 8.98 | 4.81 / 6.73 | 140.94 / 307.86 |
| scattered | 8.37 / 11.22 | 8.39 / 14.73 | 23.21 / 99.84 |

Every call here stayed on the archived sparse algorithm. All median
times were within 2.3% of Reverse. The worst p95 regression was **33.5%
on bend**, inside the predefined 50% tail limit. No repeat runs were used
to select faster timings.

### Accountability

* The hybrid used 78 failed sparse attempts, 3,016 calls to the block
  path and 7,631 compact projections, all timed. At most eight compact
  projections were needed in any measured call.
* All 5,200 hybrid outputs passed. Worst normalized objective width was
  below 1.46e−16 and worst scaled stationarity below 4.21e−14. Stock,
  Reverse, three HPIPM and four polished OSQP configurations also passed
  all calls.
* Overall, 66,781/67,600 measured calls passed. Unpolished OSQP 5 / 25
  missed stationarity 351 / 247 times. ProxQP missed 130 numerical checks
  and returned a non-success status on 91 more calls.
* AMD EPYC 9V74 on one shared host, logical CPU 0 (100% idle; aggregate
  99.89% over the guard second), GCC 14.2, Python 3.12.16. Each method
  occupies each order position once after a discarded pass.

## From individual contacts to whole paths

This [opt-in C++20 workspace](block.hpp) begins with the **unchanged**
[Reverse](../reverse/README.md) sparse path. If that attempt fails, the
new route solves whole groups of contacts together. It remains on this
route while more than eight contacts are active, below Reverse's cap of
12 so that small changes near the limit need not repeatedly pay for a
failed sparse attempt. Routing uses only current and previous solves,
not generator labels.

For an active difference, xᵢ − xᵢ₋₁ equals its signed endpoint. Within a
chain the offsets are therefore known, leaving just one unknown translation.
A box contact pins that translation, eliminating the whole chain. With
offsets o and free-chain indicator columns Z, the compact system is

    (Zᵀ P Z) z = −Zᵀ(P o + q),   x = o + Z z.

The kernel sums contiguous blocks rather than allocating Z. It factors
the reduced SPD matrix afresh on each proposal. With no free chains, no
factorization is required. Summing stationarity along a chain recovers
the pin multiplier. Summing backward recovers signed edge forces.

The solver releases wrong-sign multipliers and proposes violated rows in
blocks. Two pins guessed on one chain can be inconsistent. Release those
competing guesses, solve for the translation and consider its most
violated box wall. To avoid activating an edge just because the box is
violated, clip **only the activation guess**, never the returned point.
Every success still checks every original row. After 16 unsuccessful
compact projections or numerical failure, the header returns false;
discard those outputs. The [timed adapter](packet.cpp) then performs a
complete fresh stock solve and original-unit check.

This is not a general algorithm for arbitrary A. Assumptions match
Reverse: finite disjoint arrays, dense symmetric column-major P ≥ I/4,
A = [I; D] with D₀x = x₀ and Dᵢx = xᵢ − xᵢ₋₁, and the constant vector
at the midpoint of the D₀ bound strictly interior. These are caller
preconditions, not validated matrix properties in the solver. Only
N=50 was benchmarked. Nothing here changes stock or a controller.

**Remaining failure mode.** On the separate untimed smoke QP with
P=I, qᵢ=sin(0.1 i), boxes ±0.25, D₀ bound ±0.75 and every subsequent
difference bounded by ±0.005, the block route exhausts its 16 attempts.
The smoke requires a stock fallback and verifies its output. In
particular, the measured results do not eliminate all fallback cliffs.

## Scope and checks

The five archived sequences, including crowded, are development data.
Five more sequences use new full-rank changes in dense Gram matrices plus
positive diagonal terms. Moving18 replaces two of 18 box contacts per
frame. Density changes the count from 3 to 38 and back. Ladder uses six
four-edge chains with one pin each. Mixed redraws chains and pins every
four frames; churn redraws them every frame. Planted contacts inform
generation only; rounded binary64 problems are audited independently.
Separate development seeds exercised these families before code freeze.
The measured seed was drawn once after freezing; these are new instances
within a known shape, not unseen application families or a sealed test.

All 13 methods start from identical dense arrays. All 12 [archived
controls](../reverse/packet.cpp) run through their original wrapper.
Times include solver construction and release, conversions, updates,
rejected attempts, compact projections, any full fallback, owned outputs
and the same floating-point numerical guard. Generating input arrays,
Python dispatch, file I/O and the external exact audit are excluded.
[Per-cell results](result.json) also include first-frame median, mean,
status and gate histograms, fallback and projection counts, and worst
metrics. Status −100 indicates a guard rejection after solver success.

An independent [integer/Fraction audit](../lateral_audit.py) verifies
the curvature assumption, strict interior and all five original-unit
1e−6 checks: primal violation, projected normal, signed complementarity,
scaled stationarity and normalized objective-interval width. The
objective upper bound can use a retraction toward the center; passing
does not mean exact feasibility of the returned binary64 point.
Any failure disqualifies the method in that cell without removing its
timings. No result is a real-time guarantee or an estimate of controller
latency.

## Reproduce

Build the original comparison objects as in the [native
instructions](../native/README.md#reproduction), retaining the work,
PY, BLASFEO and HPIPM variables and pinned package versions. Then run
the following from this directory. For an offline check of the published
aggregates, only the first four commands and Python stdlib are needed.

```sh
(cd ../native && sha256sum -c native.freeze)
(cd ../reverse && sha256sum -c frozen.sha256)
sha256sum -c frozen.sha256
python3 -B rank.py result.json

set -eu
export OPENBLAS_NUM_THREADS=1 OMP_NUM_THREADS=1 MKL_NUM_THREADS=1
(cd ../reverse && sh build.sh "$work/build")
sh build.sh "$work/build"
c++ -std=c++20 -O2 -Wall -Wextra -Werror -pedantic -ffp-contract=off \
    smoke.cpp -o "$work/smoke"
"$work/smoke"
c++ -std=c++20 -O1 -ffp-contract=off -fsanitize=address,undefined \
    -fno-sanitize-recover=all -fno-pie -no-pie -fno-omit-frame-pointer \
    smoke.cpp -o "$work/smoke-san"
ASAN_OPTIONS=detect_leaks=0 "$work/smoke-san"
"$PY" -B bench.py "$work/build/block.so" --smoke
ulimit -v 4194304
taskset -c 0 timeout -s KILL 480 "$PY" -B bench.py \
    "$work/build/block.so" --seed 0xdc3cbff102ae4012 \
    --output "$work/run" > "$work/run.log"
"$PY" -B rank.py "$work/run/result.json" "$work/run/calls.jsonl"
```

The scorer checks the aggregate and recomputes gates and rankings. Given
local per-call logs it additionally rebuilds all 130 cells. The original
logs, binaries and third-party sources are not bundled.
