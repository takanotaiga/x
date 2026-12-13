# Native QP replay: where the earlier advantage ends

**Stock xqp beat the best verified native OSQP median in all 18 cells,
but beat the fastest verified external median in only six.** All six
were the fixed-Hessian arc. With changing Hessians it lost every median
comparison to the fastest eligible control. Its p95 was never the lowest
among the eligible methods, even on arc. It verified every one of its
2,160 measured solves. No xqp implementation or default changed.

The [earlier comparison](../README.md) measured Python-to-native APIs
starting from dense matrices, against a different set of controls. Its
3.06–7.15× fresh result does **not** describe a native speedup against
HPIPM. No times are pooled or subtracted across studies. This replay uses
the same 120 previously measured synthetic problems, not a new holdout.
It tests neither Autoware itself nor a controller in operation.

[Protocol](NATIVE_PROTOCOL.md) · [Stage equivalence](STAGE.md) ·
[All 225 timed rows](native.csv) · [Stage preflight](preflight.csv) ·
[Build and run metadata](native.json)

## Reading the tables

Wall time in **µs**, p50 / p95. Each cell uses 40 ordered frames in
three repeats. Fresh builds a solver per frame. Reset allows workspace
reuse but resets the iterate. Reuse allows prior solutions. For xqp a
reset or any changed Hessian requires reconstruction. Both changing
sequences change P at every step. Reset is not a guarantee that scaling,
a numerical penalty or a cached factor is recomputed.

The external winner minimizes p50 among configurations that passed all
120 checks in the cell. The reported p95 next to it is that winner’s own
tail. Ratio is its p50 divided by stock p50 **before** rounding, so >1
favors stock. The last two columns show the best eligible external p95
independently and stock’s p95 rank among eligible configurations including
itself. Removing verification would not change any external median winner.

**HD** = HPIPM dense, **HO** = HPIPM stage form, **PQ** = ProxQP dense.
S9 = SPEED at 1e−9; S12 and B12 = SPEED and BALANCE with the tighter
1e−12 complementarity tolerance. OSQP shows its termination interval;
p means polishing. All wrappers call native C/C++ APIs directly within
a C++ steady-clock interval. No PIQP C++ baseline was tested here.

## Dense API: start from identical matrices

Every solver starts with the same original P, q, A, l, u. Native matrix
conversion and setup/update, solve, copies of the 50 inputs and 100 signed
duals, and release at the end of the solver lifetime are timed. Only
shape information can be precomputed before a fresh solve.

| Case | Mode | Stock | Best external | Ratio | Best OSQP p50 | Best p95 | Stock tail rank |
|---|---|---:|---|---:|---|---|---:|
| arc | fresh | 42.5 / 129.5 | HD-S9 65.5 / 112.1 | 1.54× | 25: 328.5 | HD-S9 112.1 | 3/11 |
| sweep | fresh | 117.7 / 169.0 | HD-S9 65.0 / 97.0 | 0.55× | 10p: 459.0 | HD-S9 97.0 | 4/9 |
| switch | fresh | 131.4 / 207.9 | HD-S9 56.0 / 88.3 | 0.43× | 25: 405.4 | HD-S12 84.7 | 4/11 |
| arc | reset | 36.4 / 130.6 | PQ 52.0 / 84.7 | 1.43× | 25: 118.5 | PQ 84.7 | 4/11 |
| sweep | reset | 117.9 / 188.6 | PQ 54.4 / 83.1 | 0.46× | 25p: 235.7 | PQ 83.1 | 5/9 |
| switch | reset | 132.0 / 199.1 | HD-S9 49.4 / 83.9 | 0.37× | 10p: 280.5 | HD-S9 83.9 | 5/9 |
| arc | reuse | 7.3 / 121.1 | HD-S9 30.4 / 51.9 | 4.19× | 5: 128.6 | HD-S9 51.9 | 5/11 |
| sweep | reuse | 117.2 / 179.9 | HD-S9 30.3 / 57.8 | 0.26× | 25p: 232.8 | HD-S9 57.8 | 5/9 |
| switch | reuse | 131.6 / 179.1 | HD-S9 30.3 / 58.2 | 0.23× | 10p: 246.8 | HD-S9 58.2 | 4/8 |

## Horizon API: charge condensing or stage packing

Every solver starts from the same five-state horizon coefficients.
All dense methods pay for the [common backward elimination](lateral_stage.hpp)
on every frame. The OCP form instead packs the stage data directly and
uses classical Riccati recursion. Generating the common coefficients is
outside this boundary. This is not trajectory-to-command latency.

| Case | Mode | Stock | Best external | Ratio | Best OSQP p50 | Best p95 | Stock tail rank |
|---|---|---:|---|---:|---|---|---:|
| arc | fresh | 42.3 / 139.5 | HD-S9 69.5 / 133.2 | 1.65× | 25: 331.8 | HD-S12 120.0 | 4/14 |
| sweep | fresh | 117.6 / 146.5 | HD-S9 69.3 / 97.6 | 0.59× | 10p: 467.1 | HD-S9 97.6 | 3/12 |
| switch | fresh | 142.8 / 222.6 | HD-S9 60.2 / 98.0 | 0.42× | 25: 408.6 | HD-S9 98.0 | 4/14 |
| arc | reset | 47.0 / 154.9 | PQ 55.1 / 86.4 | 1.17× | 25: 122.5 | PQ 86.4 | 5/14 |
| sweep | reset | 120.1 / 196.5 | PQ 59.1 / 95.9 | 0.49× | 10p: 264.0 | HD-S12 90.9 | 5/12 |
| switch | reset | 133.0 / 179.5 | HD-S9 53.4 / 88.3 | 0.40× | 10p: 279.4 | HD-S12 84.0 | 5/12 |
| arc | reuse | 13.0 / 108.9 | PQ 33.2 / 84.3 | 2.55× | 25: 138.0 | HD-S12 59.6 | 5/14 |
| sweep | reuse | 116.7 / 166.2 | HD-S9 34.7 / 63.3 | 0.30× | 25p: 238.2 | HD-S9 63.3 | 5/12 |
| switch | reuse | 132.2 / 165.3 | HD-S9 34.6 / 79.3 | 0.26× | 10p: 252.6 | HD-S9 79.3 | 4/11 |

### HPIPM from the same horizon, by formulation

For this shape the strongest HPIPM median always came from **condensing
and using dense HPIPM**, not the stage solver. These are the fastest
verified HPIPM configurations by median within each formulation, including
the cost of their respective conversions. They are not the dense-API
measurements above.

| Case | Mode | Condense + HPIPM dense | Direct HPIPM stage |
|---|---|---:|---:|
| arc | fresh | HD-S9 69.5 / 133.2 | HO-S9 260.2 / 344.6 |
| sweep | fresh | HD-S9 69.3 / 97.6 | HO-S9 240.8 / 359.0 |
| switch | fresh | HD-S9 60.2 / 98.0 | HO-S9 222.9 / 310.3 |
| arc | reset | HD-S9 62.5 / 98.6 | HO-S9 239.0 / 329.0 |
| sweep | reset | HD-S9 62.6 / 136.2 | HO-S9 224.6 / 333.0 |
| switch | reset | HD-S9 53.4 / 88.3 | HO-S9 206.6 / 293.5 |
| arc | reuse | HD-S12 34.3 / 59.6 | HO-S9 118.5 / 188.5 |
| sweep | reuse | HD-S9 34.7 / 63.3 | HO-S9 118.5 / 228.4 |
| switch | reuse | HD-S9 34.6 / 79.3 | HO-S9 137.8 / 242.4 |

## What the split shows

On the dense sweep, stock reuse took 117.2 µs, with median setup/refresh
14.6 µs and solve/output 102.7 µs. HD-S9 took 65.0 µs fresh, 58.1 µs
when resetting and 30.3 µs with previous iterates. Its reuse components
were 0.9 µs and 29.3 µs. These are separate medians, not an additive
decomposition. Conversion alone does not explain the large gap. There
was no attempt to change xqp or tune on these observations.

On dense arc, stock reuse had a 7.3 µs median and a 121.1 µs p95.
This is why ranking by median alone can be misleading. Sampling three
passes on one shared host gives neither a real-time guarantee nor a
confidence interval. Small timing differences, including between
contracts, can be noise. This is a particular packing and solve
implementation, not a lower bound on any library or formulation.

## Verification and losses

The [stage gate](stage_check.py) checked both elimination directions,
objective constants and dual signs. The largest scaled matrix/vector
discrepancy was below 4.34e−13. All 1,080 **actual** untimed HPIPM
stage calls then passed the original signed KKT and objective-interval
checks. No stage cells were excluded. The same [auditor](../lateral_audit.py)
checks every measured result against the **original** dense binary64
problem, not the separately condensed reconstruction. The diagnostic
absolute first-command difference compares verified calls with stock
dense fresh on the same frame in the first pass; it is not a quality
gate. The largest among all verified calls was below 2.09e−7, and below
3.55e−10 for HPIPM.

Every measured call returned a solver-success status (27,000/27,000).
Of those, 26,532 passed all five 1e−6 checks. Every applicable method
has 1,080 calls per scope. Counts below are per named configuration,
not counts of different QPs.

| Method | Dense verified | Horizon verified | Gate misses across both scopes |
|---|---:|---:|---|
| Stock xqp | 1,080 | 1,080 | None |
| OSQP 5 | 957 | 936 | 267 stationarity |
| OSQP 25 | 1,002 | 1,011 | 147 stationarity |
| OSQP 1p, 5p, 10p, 25p (each) | 1,080 | 1,080 | None |
| ProxQP dense | 1,053 | 1,053 | 24 normal + complementarity; 30 also interval width |
| HPIPM dense S9, S12, B12 (each) | 1,080 | 1,080 | None |
| HPIPM stage S9, S12, B12 (each) | Not applicable | 1,080 | None |

All failures are included in timing distributions. An external solver’s
own status is not evidence it passed the independent gate. Detailed row
maxima and verified first-command pair counts are in [native.csv](native.csv).

## Reproduction

Linux x86-64, shared Xeon Platinum 8573C, GCC 14.2, single logical CPU 7,
4 GiB address-space limit, 100% idle in the one-second guard. Versions
are in [native.json](native.json). The runners use NumPy and Python to
generate fixtures and check results **outside** the native timing window.
The OSQP C functions come from the wheel's double/int builtin extension;
the wrapper keeps the GIL for any native diagnostics. ProxQP is compiled
from the ProxSuite and Eigen headers. These are benchmark dependencies
only. No third-party solver is linked into the standalone xqp header.

From this directory, check the committed summary, stage proof and frozen
sources. The summary checker needs only the Python standard library;
rebuilding stage data requires the pinned numerical packages.

```sh
sha256sum -c native.freeze
python3 -B verify_native.py
export OPENBLAS_NUM_THREADS=1 OMP_NUM_THREADS=1 MKL_NUM_THREADS=1
python3 -B stage_check.py
```

Use a clean local scratch directory outside the checkout for reference
sources, builds and logs. Build unmodified [BLASFEO](https://github.com/giaf/blasfeo/tree/1fe2654d7a1c645b8c0bca4c20c4cc32267c2212)
and [HPIPM](https://github.com/giaf/hpipm/tree/7fea85aad79cb0b1e55364a3cb81dbdb91d96b03)
with their default Makefile targets. The latter revision precedes an
upstream source/header build mismatch at 199db75; the builds were fixed
before scoring. No upstream code is included here.

```sh
set -eu
work=$(mktemp -d)
export HPIPM="$work/hpipm" BLASFEO="$work/blasfeo" PY=python3
pin() {
    git init -q "$1"
    git -C "$1" fetch --no-tags --depth=1 "https://github.com/giaf/$2.git" "$3"
    git -C "$1" switch --detach FETCH_HEAD
    test "$(git -C "$1" rev-parse HEAD)" = "$3"
}
pin "$BLASFEO" blasfeo 1fe2654d7a1c645b8c0bca4c20c4cc32267c2212
pin "$HPIPM" hpipm 7fea85aad79cb0b1e55364a3cb81dbdb91d96b03
make -C "$BLASFEO" -j1 static_library
make -C "$HPIPM" -j1 static_library BLASFEO_PATH="$BLASFEO"
sh build_native.sh "$work/build"
```

Use an idle logical CPU. The smoke run uses three separate, untimed
problems. The replay checks stage equivalence and preflights before
measuring. Setup and output copies are timed within the C++ wrapper;
Python packet dispatch, audit and file I/O are not.

```sh
CPU=7
ulimit -v 4194304
taskset -c "$CPU" "$PY" -B native_replay.py "$work/build/native.so" --smoke
taskset -c "$CPU" timeout -s KILL 480 "$PY" -B native_replay.py     "$work/build/native.so" --output "$work/run" > "$work/solver.log"
"$PY" -B verify_native.py --evidence "$work/run" --logs "$work/run"
```

Each new replay writes `measured.jsonl` and `preflight.jsonl` locally.
The optional `--logs` check independently rebuilds every call count, gate
histogram, metric maximum, p50, p95 and first-command comparison from
these per-call records and compares them to the corresponding CSVs.
Without those logs the offline check verifies inventory, template hashes,
coverage, resource metadata and recomputes winners from the committed
aggregates, **not** raw measurements. A new run may have different
timings, floating-point outputs or eligibility. The original records and
native binaries are not bundled.
