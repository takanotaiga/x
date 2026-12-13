# QPLIB v9: five passes, tied with OSQP and PIQP

[Prespecified population and gates](PLAN.md) · [Reference audit and rerun](README.md) ·
[All 56 groups](v9.csv) · [Trial evidence](evidence-v9/v9.jsonl.gz)

All 14 problems loaded, with no replacements or retries. **xqp passed 5/14**:
all three box problems (CCB), one of three CCL and one of eight DCL.
It did not pass any of the three problems above 40,000 variables. The scope
is the selected problems under these budgets, not all of QPLIB or a
demonstration of asymptotic scaling.

## Coverage before timing

Each pass required solved status and four numerical KKT checks on **all
three** cold trials, plus a one-sided objective test when an exactly
feasible upper bound was available. The first three breakdown columns
partition the passes; the last two overlap them.

| Solver | Passed / 14 | KKT only / 10 | Supplied bound / 3 | Constructed bound / 1 | Exactly feasible among passes | Value enclosed among passes |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| xqp v9 | 5 | 2 | 3 | 0 | 2 | 0 |
| OSQP 1.1.3 direct | 5 | 2 | 3 | 0 | 2 | 2 |
| PIQP 0.8.1 sparse | 5 | 3 | 2 | 0 | 2 | 1 |
| ProxQP 0.8.4 sparse | 3 | 0 | 3 | 0 | 2 | 1 |

Ten supplied points were not exactly feasible. Only three supplied points
gave bounds. The fourth bound, on 10038, came from a separately verified
zero vector; the solution file was empty. No solver passed that case.
The CSV's `upper_checked` marks cases **subject to** the extra check,
including timeouts where no measured trial returned.

Exact feasibility refers to the returned iterate in the decimal model.
An enclosure instead bounds the optimal **value** to relative width
≤1e-6, conditional on the source's convexity. xqp's two finite widths,
2.65e-6 on 8792 and 4.18e-5 on 8991, missed this threshold. PIQP enclosed
8792 but failed its normal-cone check, so that row is not a pass. No
contradictory bounds were found.

Of 56 groups, 27 timed out and 11 others failed. All failures by solver:

* xqp: 6 timeouts and 3 profile limits.
* OSQP: 5 timeouts, 3 iteration limits and 1 dual-infeasible status. That
  status is not treated as a verified infeasibility certificate.
* PIQP: 6 timeouts and 3 normal-cone failures.
* ProxQP: 10 timeouts and 1 gap failure.

## Timing on mutual passes only

| Control | Both | xqp only | Control only | Neither | xqp faster | Median control / xqp |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| OSQP | 4 | 1 | 1 | 8 | 2/4 | 9.749 |
| PIQP | 4 | 1 | 1 | 8 | 2/4 | 1.541 |
| ProxQP | 3 | 2 | 0 | 9 | 2/3 | 34.870 |

These tiny intersections do **not** establish a general speedup. For
example, the four OSQP/xqp ratios were 0.154, 0.586, 18.913 and 52.143
in sorted order. The median averages the two middle ratios even though
each solver won twice. Each ratio divides the solvers' medians of native
setup plus first solve; failed groups received no timing credit.

The run used CPU 6, single-threaded BLAS, GCC 14.2, Python 3.12.16 and
2 GiB address space per process. Loading was capped at 60 s per problem;
each 15 s solver group included one discarded call, three measured cold
calls and numerical validation. Exact audits and loading were not charged
to native time. The first evidence line records hashes, flags and versions.
Header SHA-256:
`eebc1def6fd38ffcddedec3718908274dc6deb6080131afbfbf3a181be8c9024`.

## Re-score without a solver or network

From this directory with Python 3.12:

```sh
python3 -B score.py evidence-v9/v9.jsonl.gz --rows rows.csv > scores.json
cmp rows.csv v9.csv
gzip -dc evidence-v9/v9.jsonl.gz | sha256sum
```

Uncompressed SHA-256:
`dfbdb93c793a48e7fd7697dbe977a5e04fb3794f30a04b47c1afa83b244c7f3a`.
Re-scoring checks the recorded metrics, widths and completeness. Recomputing
the residuals from vectors requires the [full rerun](README.md#reproduce).
