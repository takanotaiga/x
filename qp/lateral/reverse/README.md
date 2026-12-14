# Reverse path: changing dense QPs with few active bounds

The [previous native replay](../native/README.md) found that stock xqp
lost both changing-Hessian sequences to dense HPIPM. In this separate
run, an **opt-in** C++20 solver for the box + first-difference shape beat
the best eligible control on both, including setup, output and an
original-unit numerical check. It also won two new sparse-contact
sequences but **lost badly with 18 active bounds**. No stock header,
default or previous timing was changed.

[Plan](PLAN.md) · [Solver](reverse.hpp) · [Timed packet](packet.cpp) ·
[All 60 cells](result.json) · [Offline scorer](score.py)

## Dense input to checked solution

Microseconds, median / nearest-rank p95, lower is better. Each cell is
40 ordered synthetic frames repeated 12 times from empty, **not** 480
independent QPs. Best p50 and p95 are selected separately from all
fully verified controls (including stock). S9 and S12 denote HPIPM
dense SPEED with complementarity tolerance 1e-9 and 1e-12.

| Sequence | Reverse incl. fallback | Stock xqp | Best control p50 | Best control p95 | Best / reverse p50, p95 | Fallback |
|---|---:|---:|---:|---:|---:|---:|
| sweep, public | 4.93 / 9.59 | 128.41 / 267.13 | S9 29.29 | S12 96.78 | 5.94×, 10.10× | 0/480 |
| switch, public | 4.90 / 7.76 | 141.42 / 280.25 | S9 29.51 | S12 86.64 | 6.03×, 11.16× | 0/480 |
| bend, new lateral | 4.83 / 7.48 | 136.26 / 242.71 | S9 29.24 | S9 74.99 | 6.06×, 10.02× | 0/480 |
| scattered, new Gram | 8.31 / 13.83 | 23.20 / 68.32 | stock 23.20 | stock 68.32 | 2.79×, 4.94× | 0/480 |
| crowded, new stress | 555.56 / 836.11 | 514.30 / 850.66 | S9 46.78 | S9 106.25 | 0.084×, 0.127× | 480/480 |

The first two rows passed the predeclared 1.5× median and 1.25× tail
thresholds. Both replication rows also passed. Even comparing *checked*
reverse to controls *without* their numerical check, the first two median
ratios are 5.81× and 5.89×. First-frame reverse medians, in table order,
were 10.27, 13.53, 11.23, 14.16 and 810.20 µs. Arithmetic means across
all frames were 7.88, 6.00, 6.51, 9.54 and 530.69 µs. These are measurements
on one shared host, not confidence intervals or real-time guarantees.

## What changed

On every transition of both original sequences, all 2,500 Hessian entries
change and the difference has numerical rank 50 (NumPy default). Updating
only a few diagonal elements is not an option. Instead:

1. Refactor every frame from the far end: P = Bᵀ B with **lower** triangular
   B. For w = Bx, the unconstrained target is w₀ = −B⁻ᵀq. Retain only the
   previous signed working set, not a numerical factor or old solution.
2. For an active row ending at index i, its transformed normal B⁻ᵀa
   has support only through i. Project w₀ onto the active hyperplanes
   using that small Gram system. Recover the full primal and signed
   multipliers. Drop a wrong-sign contact or add the worst violation.
3. Stop after at most 16 projections, with at most 12 active rows.
   A bad pivot, failed guard or exhausted budget discards the proposal.
   The [wrapper](packet.cpp) then pays for a fresh stock solve and
   recheck. The standalone header instead returns false; ignore outputs
   on false. It never declares infeasibility or unboundedness.

The reverse order helps when active bounds cluster near the start of the
horizon. The experiment measures the **entire** new route, not the isolated
causal effect of ordering. The scattered sequence uses three moving box
contacts on unrelated dense Gram matrices. The crowded version uses 18,
over the cap. It pays for a failed attempt **and** stock, taking 11.9×
the best median time. There is no adaptive bypass in this experiment.

## Accuracy, scope and costs

All cases use N=50 with fixed A = [I; D], D₀x = x₀ and Dᵢx = xᵢ−xᵢ₋₁.
The compact API takes that shape as a precondition. Require finite,
disjoint arguments, symmetric full binary64 P in column-major order,
P ≥ I/4 and an interior constant vector whose entries are the midpoint
of the first difference bound. These are domain assumptions, **not**
proven by the solver. This code is not qualified for arbitrary A,
singular or indefinite P, equalities, different dimensions, or controller
deployment. In particular the N=1 instantiation emits an array-bounds
warning with GCC 14.2 and strict warnings as errors. The measured N=50
build and smoke dimensions 4, 19 and 50 compile with strict warnings.

All 12 methods take the same dense input. The timed C++ guard uses
floating-point primal violation, projected normal, signed complementarity,
scaled stationarity and normalized objective-interval width at 1e−6.
A separate **untimed** [integer/Fraction audit](../lateral_audit.py)
checks the shape, SPD bound, interior center and all five metrics on
the original binary64 data. The interval uses a lower bound from the
Lagrangian and curvature and, when necessary, an upper bound after
retraction toward the center. Passing is a tolerance claim, not exact
feasibility of the returned point. The guard itself is not a certificate.

The candidate plus fallback passed **2,400/2,400** checked and audited
calls. Its worst normalized objective width was 1.28e−10 including
fallback, below 9.52e−17 without it. Stock and all three HPIPM methods
passed every call. Of 28,800 total calls, 28,140 passed. The unpolished
OSQP 5 / 25 variants missed stationarity 324 / 228 times respectively;
ProxQP missed 108 normal and complementarity checks on switch, including
60 interval-width misses. Guard and exact audit failures agreed. No
failed calls were removed from timing. Status −100 means numerical guard
rejection following a solver-success status.

The [original wrappers](../native/NATIVE_PROTOCOL.md) are reused unchanged
for stock, six native OSQP configurations, ProxQP and three HPIPM dense
configurations. The timer includes all solver preparation, changing-P
handling, allocation and release, any fallback, owned primal and dual
outputs and numerical guard. Controls check P for changes where required;
reverse always refactors. Input generation, external exact audit, Python
dispatch and file I/O are outside. No horizon conversion, fixed-P,
isolated cold-start or end-to-end vehicle claim is made. The same-seed
new sequences are reproducible tests, not a sealed holdout.

## Reproduce

Linux x86-64, AMD EPYC 9V74, CPU 0, 100% pinned and 99.89% aggregate
idle over the pre-run second. GCC 14.2, Python 3.12.16. Use the exact
versions in [native.json](../native/native.json) and follow the
[original build](../native/README.md#reproduction) through the native
object build. Keep its exported HPIPM, BLASFEO, PY and work variables.
Run the following in this directory. Set PY=python3 if needed.

```sh
set -eu
(cd ../native && sha256sum -c native.freeze)
sha256sum -c frozen.sha256
python3 -B score.py result.json
export OPENBLAS_NUM_THREADS=1 OMP_NUM_THREADS=1 MKL_NUM_THREADS=1
c++ -std=c++20 -Wall -Wextra -Werror -pedantic -O2 -ffp-contract=off \
    smoke.cpp -o "$work/smoke"
"$work/smoke"
c++ -std=c++20 -O1 -ffp-contract=off -fsanitize=address,undefined \
    -fno-sanitize-recover=all -fno-pie -no-pie -fno-omit-frame-pointer \
    smoke.cpp -o "$work/smoke-san"
ASAN_OPTIONS=detect_leaks=0 "$work/smoke-san"
sh build.sh "$work/build"
"$PY" -B replay.py "$work/build/reverse.so" --smoke
ulimit -v 4194304
taskset -c 0 timeout -s KILL 480 "$PY" -B replay.py \
    "$work/build/reverse.so" --seed 0xbca54295018d8e58 \
    --output "$work/run" > "$work/run.log"
"$PY" -B score.py "$work/run/result.json" "$work/run/calls.jsonl"
```

The unsigned seed was drawn after source freeze. One warm-up is discarded;
method order rotates through all 12 positions; each measured sequence
starts empty. The runner refuses a busy host before timing. The scorer
alone checks the committed aggregate and recomputes rankings, not the
original measurements. With local logs it rebuilds every cell from all
per-call records. No reference binaries, raw logs or third-party sources
are bundled.
