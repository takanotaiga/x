# QPLIB v9 input and verification freeze

[Population, license and gates](PLAN.md) · [Web inventory](qplib.csv) ·
[28 exact source hashes](inputs.csv) · [14 reference audits](references.jsonl)

The solver header is fixed at SHA-256
`eebc1def6fd38ffcddedec3718908274dc6deb6080131afbfbf3a181be8c9024`.
The 28 pinned HTTP payloads total 94,399,807 bytes. No model or solution
vectors are included here. Each row in the reference audit was computed
without importing any solver. The reference audit was repeated and matched
byte for byte before any candidate or control solve on these instances.

## Reference audit

The [QPLIB formulation](https://qplib.zib.de/doc.html) uses a lower
triangle H in `0.5 xᵀ H x`. Thus for a symmetric solver interface
`P = (H + Hᵀ) / 2`: off-diagonal entries are halved, not doubled. See
also [Furini et al., Table 8](https://optimization-online.org/wp-content/uploads/2017/02/5846.pdf).
Preserve objective constants, original general rows and every finite
variable bound as identity rows, dropping no finite endpoint. Each model's
own infinity marker is compared as a decimal, before converting to binary64.

Thirteen nonempty solution files begin with `objvar`. Their GAMS labels
start at `x2` for the first QP variable and extend through `x(n+1)`;
omitted coordinates are zero. This convention reproduced each file's
objective to normalized error below 1.61e-13. The maximum normalized
discrepancy from the rounded web table was below 3.71e-9 across all 14
checks. Agreement with the objective alone does not establish feasibility.

* Exactly three **supplied** points are feasible in the original decimal
  model: 8790, 8792 and 8991. Their recomputed objectives are upper bounds.
* On ten other supplied points the original decimal constraints have
  nonzero violations. This includes 9002, with maximum absolute violation
  about 1.00136e-5 on the text representation. Do not equate that text with
  the precision of a solution reported separately by the source. These ten
  cases have no reference objective gate.
* [10038.sol](https://qplib.zib.de/sol/QPLIB_10038.sol) was HTTP 200 with
  **zero bytes** on two downloads. There was no supplied point to read.
  We separately constructed the zero vector, and proved feasibility and
  objective zero by exact decimal arithmetic. This yields a fourth upper
  bound, flagged `constructed_zero_empty_file_no_published_point`.
  Neither this candidate nor any source point enters a solver.

Six source models have more variables with finite bounds than the web
metadata indicates. The program always uses the actual file, not the web
count. These disagreements change neither eligibility nor the sample.

| ID | Web: one or both bounds | Model: one or both bounds |
| --- | ---: | ---: |
| 8495 | 22,743 | 27,543 |
| 8500 | 63,001 | 250,997 |
| 8845 | 440 | 1,546 |
| 8906 | 1,941 | 5,223 |
| 10034 | 401 | 40,400 |
| 10038 | 801 | 160,800 |

## Reproduce

From the repo root use Linux, GCC 14, Python 3.12 and
[the benchmark environment](../requirements-bench.txt). Use the v9
checkout and choose an available logical CPU. No upstream code is run.

```sh
work=$(mktemp -d)
cpu=6
digest=eebc1def6fd38ffcddedec3718908274dc6deb6080131afbfbf3a181be8c9024
python3 -B qp/fresh/synthetic.py
python3 -B qp/fresh/bench.py --cpu "$cpu" --sha256 "$digest" \
    --synthetic --out "$work/test"
python3 -B qp/fresh/download.py "$work/data"
python3 -B qp/fresh/verify.py --cpu "$cpu" "$work/data" > "$work/check.jsonl"
cmp "$work/check.jsonl" qp/fresh/references.jsonl
```

Download and verification are separate from solver execution. If a source
has changed, stop rather than substitute it. The 12 synthetic groups test
CCB, CCL and DCL inputs, three measured repetitions, one-sided comparisons
against a worse point, decimal infeasibility below binary64 resolution,
sparse conversion, child isolation and exact bound calculations.

```sh
python3 -B qp/fresh/bench.py --cpu "$cpu" --sha256 "$digest" \
    --data "$work/data" --out "$work/run"
python3 -B qp/fresh/score.py "$work/run/evidence.jsonl" --rows "$work/rows.csv" > "$work/scores.json"
```

The 60 s load cap includes reference verification. Every solver/problem
group has a 15 s cap including one discarded and three measured cold
calls, four numerical checks and the upper test where available. The
2 GiB ceiling applies per process. A single worker runs at a time. The
[previous native timing rules](../holdout/SCORING.md) apply. After each
group, the exact bound audit runs outside the native timers and group cap.
Add `--resume` only to restart an interrupted run with identical metadata:
the lock prevents overlap, completed groups are kept, and unfinished
groups in an interrupted problem are failures, not retries.

The numerical pass requires three solved statuses and all applicable
checks on every repetition. For a finite reported solution the bound
audit reinterprets binary64 x and y exactly against the source decimals.
It checks feasibility and computes the tangent lower bound in the plan.
The arithmetic traps inexact operations at 5,000 digits; an error or
unbounded term is not a certificate. Only the displayed normalized width
is rounded. A verified feasible candidate can tighten the upper bound.
`enclosed` means the **problem's optimal value**, conditional on the
published convexity, was enclosed to relative width ≤1e-6 on all three
trials. It does not mean the returned iterate is exactly feasible; that
is reported separately. A contradictory bound fails the audit. Repeated
identical vectors share one audit keyed by SHA-256 of the concatenated
little-endian binary64 primal and dual vectors. The vectors stay local.
