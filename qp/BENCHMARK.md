# Synthetic QP comparison: first measured snapshot

These are measurements, **not a general dominance claim**. The benchmark uses
known optima and many smooth updates. In particular, eight families keep a
fixed active set; a cached working-set factor is unusually effective there.
The absolute times are from one shared virtual machine, not controlled hardware.

## Reproduce

Build xqp with no libraries and install the comparison tools in a separate
environment. Run in this directory, selecting an available CPU in place of 7.

```sh
python3 -m venv /tmp/qp-env
/tmp/qp-env/bin/python -m pip install -r requirements-bench.txt
g++ -std=c++20 -O3 -Wall -Wextra -Werror -pedantic -fPIC -shared bridge.cpp -o /tmp/bridge.so
taskset -c 7 /tmp/qp-env/bin/python compare.py --lib /tmp/bridge.so \
    --raw --repeats 5 --updates 5 --seeds 347 881 2027 > /tmp/qp-raw.jsonl
python3 summarize.py < /tmp/qp-raw.jsonl > /tmp/qp-summary.csv
```

Recorded: x86-64 Intel Xeon Platinum 8573C virtual CPU, logical CPU 7,
GCC 14.2.0, Python 3.12.16, NumPy 2.5.5, SciPy 1.18.1,
[OSQP 1.1.3](https://osqp.org/docs/interfaces/python.html) builtin direct
solver and [PIQP 0.8.1](https://github.com/PREDICT-EPFL/piqp) AVX512 wheel.
All runs single-threaded. The measured qp.hpp SHA-256 was
`cb989a2bd75e90001eaee4c4095f7154106ea4bc28aef0ce8f94029cb52c374e`.
Use the commit containing this table when reproducing a historical snapshot.

## What was timed

Nine deterministic families × two sizes × three seeds = 54 groups. Each
group runs one unmeasured sequence per solver, then five new instances in
rotating solver order. Each instance solves the initial QP and then five
distinct updates of q and the bound vectors with unchanged matrices. In
`churn` the bounds stay fixed but the optimal active set changes.
Warm here means **reusing a solver instance**, not that every method reuses
its iterates in the same way.

* Each solver receives already formatted input: xqp lower P and full A as
  CSR, OSQP upper P and A as CSC, PIQP dense or CSC with equality rows split
  and native variable bounds for identity matrices. No data generation,
  sparse format conversion, equality splitting or independent validation is
  charged to any solver. The comparison does not measure data ingestion.
* Cold = native setup plus first solve. Warm = native vector update plus solve.
  xqp times constructing its owning inputs, validating and copying matrices,
  copying q/l/u and solving with a monotonic clock inside the C++ adapter.
  Factorization is lazy and **included** in the first solve. Result transfer
  to Python is outside this timer. OSQP and PIQP supply native setup, solve
  and update times. Python API elapsed times are also recorded as a sanity
  check, never used for ratios. No Python interpreter startup is timed.
* All solvers request absolute and relative tolerances of 1e−7. OSQP uses
  4,000 iterations maximum, adaptive penalty, default scaling, termination
  checks every 25 steps, warm starts and no polishing. PIQP uses default
  algorithm settings with timing enabled, a single thread and both duality
  gap tolerances set to 1e−7. xqp uses default settings. This tests specific
  configurations, **not** a sweep of individually optimized settings.

## Verification and results

[The generator](cases.py) picks primal and complementary signed dual
variables, constructs bounds around Ax and sets q = −Px − Aᵀy. Positive
semidefiniteness follows from the construction. The solver receives only P,
A, q, l, u. The [independent checker](compare.py) requires solved status and
four normalized errors ≤ 1e−6 in original coordinates. These are:

1. Distance of Ax to the interval in infinity norm divided by 1 + ‖Ax‖∞.
2. Stationarity norm divided by 1 + max(‖Px‖∞, ‖q‖∞, ‖Aᵀy‖∞).
3. Maximum absolute multiplier times slack at its signed endpoint, divided by
   1 + ‖y‖∞ max(1, ‖Ax‖∞). An absent endpoint uses unit slack to detect
   wrong-sign multipliers.
4. Absolute objective deviation from the known minimum divided by 1 + |f*|.

[Complete compressed trial records](evidence/synthetic-v4-trials.jsonl.gz)
can regenerate the CSV with `gzip -dc ... | python3 summarize.py`.
[All timing and accuracy rows](timings.csv) report each median in microseconds
and each worst error across the 5 cold or 25 warm solves. The native column
is the median of **sums**, not the sum of medians. Ratios below are reference
native median / xqp native median, then the median of those per-group ratios.
A group is eligible only if **every** solve passed for both solvers in that
phase. Larger than 1 means xqp was faster.

| Reference | Phase | Eligible | xqp faster | Median | Min–max |
|---|---|---:|---:|---:|---:|
| OSQP | cold | 54/54 | 54 | 7.67× | 2.04–56.91× |
| OSQP | warm | 54/54 | 54 | 23.55× | 4.70–99.27× |
| PIQP sparse | cold | 52/54 | 51 | 5.94× | 0.92–21.88× |
| PIQP sparse | warm | 50/54 | 50 | 19.11× | 3.97–433.75× |
| PIQP dense | cold | 12/12 | 10 | 2.30× | 0.70–3.75× |
| PIQP dense | warm | 12/12 | 12 | 10.28× | 3.89–23.78× |

xqp and OSQP each passed 1,620/1,620 checks. PIQP sparse passed 1,560/1,620;
its excluded groups were churn and scaled cases failing the common
complementarity gate. PIQP dense was run on the dense and equality families
only and passed 360/360. It beat xqp on two cold groups, including a 96-variable
mixed dense case where xqp needed about 1.44 times as long.

| Family | n | OSQP / xqp cold | OSQP / xqp warm |
|---|---|---:|---:|
| Independent box constraints | 64, 2048 | 29.82× | 27.36× |
| Coupled box with active-set churn | 64, 512 | 7.65× | 5.96× |
| Banded first differences | 96, 1024 | 8.45× | 18.39× |
| Interleaved scalar dynamics | 96, 768 | 7.88× | 22.30× |
| Dense mixed constraints | 24, 96 | 5.45× | 35.70× |
| Dense equalities | 24, 96 | 7.77× | 29.43× |
| Random graph | 48, 192 | 5.36× | 35.40× |
| Anchored semidefinite chain | 48, 192 | 6.75× | 17.47× |
| Diagonal curvature range 10⁶ | 48, 192 | 41.28× | 70.43× |

This suite does not settle performance on real optimization workloads,
large irregular graphs, infeasibility, cold-start robustness or badly scaled
near-singular systems. Small KKT residuals alone can coexist with large
forward or objective errors on ill-conditioned inputs. In particular, do not
interpret these 54 groups as a success rate for arbitrary QPs.
