# Original-unit screen: stock xqp fails

[Plan](PLAN.md) · [Frozen inputs and sources](freeze.json) · [All rows](rows.csv)
· [Scorer](gate.py)

On the unmodified [stock header](https://github.com/takanotaiga/x/blob/1c640b96bd09d67162f51a17e682a5dca01cbbc4/qp/qp.hpp),
a small residual can accompany a wrong objective **even in the identity
encoding**. Separately, changing units can turn a pass into a miss. This
untimed screen has six analytic originals, not 84 independent instances.
It neither changes the solver nor compares its speed to anything.

| Per tolerance | 1e-4 | 1e-7 |
|---|---:|---:|
| Correct status / 42 calls | 42 | 41 |
| Reported solved / 28 bounded calls | 28 | 27 |
| Original KKT passes among those reported solved | 22 | 24 |
| Original objective passes among those reported solved | 20 | 20 |
| Both KKT and objective pass | 15 | 18 |
| Exact rays in both representations / 14 | 14 | 14 |
| **Accepted / 42** | **29** | **32** |
| Identities accepted / 6 | 5 | 5 |
| Both pass / loss / gain / both fail vs identity (36 pairs) | 24 / 6 / 0 / 6 | 27 / 3 / 0 / 6 |

## Where it breaks

* **Wide box.** On the original 32-variable problem at both tolerances,
  stock returns `solved` with zero feasibility and normal errors and normalized
  stationarity 9.31322574e-10 (a ratio, not an absolute gradient). The
  objective at the actual returned x is exactly
  `-5368709116650859/19342813113834066795298816` (about -2.77556e-10),
  not the minimum -1/2048. Normalized discrepancy: **4.88042670e-4**.
  Across both tolerances and all seven encodings, 13 solutions pass KKT but
  fail objective. The remaining call (cost up, 1e-7) hits an iteration limit.
  The synthetic x=y=0 control instead has **absolute** stationarity 2^-30,
  normalized stationarity 1/(2^30+1) and objective exactly zero. Neither is
  a result from the rejected experimental implementation; it was not run.
* **Cost down (divide objective by 4096).** Mixed SPD and nonunique flat fail
  original stationarity at both tolerances, dependent equalities only at 1e-4.
  All five still pass the objective check.
* **Combined.** At 1e-4 all three of those cases fail original stationarity;
  at 1e-7 only mixed does. Mixed also fails objective at both tolerances.
  These and the cost-down cases account for every loss relative to identity.
  Variables, rows or shuffle alone introduce no additional losses here.
* **Certificates.** Both exact Farkas and recession checks pass in every
  encoding. This is only one original of each kind.

Here `solved` is the unmodified solver's status, not a claim that it issued
an objective certificate. Each fresh solver sets `abs_tol = rel_tol` to the
column label in the units of its own input. All other options stay at their
defaults. The external [scoring rules](PLAN.md) use normalized residuals
and a separate objective test; they do not reproduce internal stopping logic.
All 55 reported solutions pass the numerical KKT screen **in the units
given to the solver**. Absolute tolerances are not invariant to a change of
units; an original-unit rejection need not violate a solver's own stopping
rule. The objective screen is an additional end-to-end requirement. No
inference about other workloads or performance follows.

## Replay from this snapshot

Linux x86-64, AMD EPYC 9V74, one pinned CPU, GCC 14.2.0, CPython 3.12.16,
4 GiB address-space cap. No third-party Python modules. The plan-only
command checks synthetic controls and prints the manifest without compiling
or solving. The default command verifies the manifest before compilation.
It writes every result before returning **1** if any row fails. Run in a
checkout containing the two pinned input sources; the manifest detects drift.

```sh
cd qp/representation
python3 -B gate.py --plan | diff - freeze.json
(ulimit -v 4194304; timeout 135s taskset -c 2 python3 -B gate.py) > /tmp/xqp-views.csv
# Expected exit: 1 for this snapshot. Choose an available CPU on your machine.
diff -u rows.csv /tmp/xqp-views.csv
```

CSV flags use 1/0, blank when not evaluated. `raw_*` refers to units passed
to xqp. Other metrics are original-unit values. `optimum` and `f` are exact
rational values, and displayed normalized errors use nine significant digits;
decisions use unrounded rationals. Floating-point solver output can vary by
toolchain. The input hash covers the generated stdin for all 84 calls.
