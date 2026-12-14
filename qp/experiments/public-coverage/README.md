# Where do the opt-in solvers apply on public inputs?

**None of the 26 small Maros–Mészáros problems fits the
[Graph-start](../graph-start/README.md) input contract.** The fast
synthetic results for its Network core do not transfer by direct
dispatch. The other 112 are outside this audit's size budget. This is
a public development set previously used in this repository, not a
blind sample or an evaluation of all large cases.

[Plan](PLAN.md) · [Frozen inputs](population.jsonl) ·
[Source hashes](frozen.sha256) · [Per-problem outcomes](result.jsonl)

## Counts

All small inputs had positive semidefinite binary64 Hessians under
independent exact elimination. We kept every equality and one-sided row,
dropping only fully free rows. No timeouts, resource or load failures.

| Method | Eligible | Returned a point | Four numerical gates | Exactly feasible | Strict pass | Exact KKT |
|---|---:|---:|---:|---:|---:|---:|
| Stock | 26 | 26 | 26 | 7 | 7 | 1 |
| [Box](../certified-box/README.md) | 26 | 3 | 2 | 3 | 2 | 0 |
| [Face](../certified-face/README.md), including Box | 16 | 14 | 13 | 14 | 13 | 11 |
| [Curvature](../certified-curvature/README.md) | 21 | 5 | 5 | 5 | 5 | 0 |
| Quotient / Graph-start | 0 | — | — | — | — | — |

* **Stock:** all returned solved and met the four 1e−6 residual gates.
  Nineteen had nonzero primal violations, ranging from about 1.5e−17 to
  2.0e−7. These are **not** 19 ordinary solver failures. They cannot serve
  directly as exact feasible upper bounds. Every returned stock objective
  agreed with the rounded table to 1e−6 relative to 1+|table|; that alone
  does not prove optimality.
* **Box:** 15 lacked usable finite singleton cover, eight failed exact
  feasibility. HS21 is a certified optimal corner. Its primal-only
  prepass supplies no multipliers. Using zero as specified gives scaled
  stationarity 0.03846 and fails our *additional* primal-dual gate, not
  the objective proof. The same result appears inside Face.
* **Face:** three Box returns and 11 extra exact KKT recoveries.
  LOTSCHD and QAFIRO remained unresolved even after trying signed
  active sets. Ten small cases exceed its n ≤ 64 or m ≤ 192 caps.
* **Curvature:** ten had no usable strict lower-curvature proof and six
  failed exact feasibility; five more exceed n ≤ 64. None of the five
  successes expanded stock's strict coverage.
* **Graph-start:** among the 26, 19 have one-sided rows, 16 have at least
  one equality not supported even by the two-entry shape test, 15 lack
  suitable finite leading boxes even allowing row reordering, nine have
  unsupported row widths and five lie outside n ≤ m ≤ 288. Counts overlap.
  No solver call was made on an incompatible input. The harness aborts
  if this pinned corpus unexpectedly acquires a compatible case.

At least one method passed strictly on **14/26**. This is a union of
separate experiments, not a new solver or a runtime result. The remaining
12 are DUAL1, DUAL2, DUAL4, DUALC1, DUALC2, DUALC5, DUALC8, KSIP,
LOTSCHD, QAFIRO, QPCBLEND and QSHARE2B. No production settings changed.

## What a strict pass means

The [C++20 driver](drive.cpp) calls the opt-in interfaces on the original
sorted CSR data. The [independent verifier](exact.py) reconstructs the
MAT doubles and output doubles as exact fractions; Face's rational
rescues are transferred as integer triples. The four numerical checks
use the original units: absolute primal and projected-normal residuals,
complementarity divided by 1+|y_i| and componentwise scaled stationarity.
All must be at most 1e−6. A nonzero multiplier on a missing endpoint
fails. Additionally require **exact** primal feasibility, which includes
all equalities, and the following objective certificate.

For f with its original constant, let g = Px+q+Aᵀy, b the endpoint selected
by each multiplier's sign, and U = f(x). For feasible z,

    f(z) ≥ U + yᵀ(Ax−b) + gᵀ(z−x) + (z−x)ᵀP(z−x)/2.

The last two terms are bounded below by −max gᵀ(x−z) over the singleton
outer box if that support is finite. Alternatively, if Pw=g, completing
the square bounds them by −gᵀw/2. This second bound works even when
P is singular if the transformed right-hand side vanishes at every zero
pivot. We compute the quadratic form by fraction-free elimination without
an inverse. Use the tighter available lower bound L; neither available
means no pass. Require U−L ≤ 1e−6 (1+max(0,L,−U)). The normalization is
conservative for 1+|optimum| even when an objective offset nearly cancels
the variable part. Exact KKT is reported separately.

## Reproduce

From this directory, Linux, GCC 14.2, Python 3.12.16, NumPy 2.3.5,
SciPy 1.17.0. The [original setup](../../PUBLIC.md) links both inputs:
the [MAT archive](https://github.com/qpsolvers/maros_meszaros_qpbenchmark/tree/afa738d9a66aca7f5ae223034c72f2e9c6866aff)
and [Maros–Mészáros table](https://github.com/YimingYAN/QP-Test-Problems/blob/master/QPS_Files/00README.QP).
The code checks the commit, every uncompressed MAT digest and the table
digest. The table values are historical solver output, not exact optima.
Only local records contain the returned vectors. No source from either
external repository is executed.

```sh
set -eu
sha256sum -c frozen.sha256
export OPENBLAS_NUM_THREADS=1 OMP_NUM_THREADS=1 MKL_NUM_THREADS=1
work=$(mktemp -d)
rev=afa738d9a66aca7f5ae223034c72f2e9c6866aff
curl -fsSL "https://codeload.github.com/qpsolvers/maros_meszaros_qpbenchmark/zip/$rev" -o "$work/mm.zip"
curl -fsSL https://raw.githubusercontent.com/YimingYAN/QP-Test-Problems/master/QPS_Files/00README.QP -o "$work/00README.QP"
python3 -B tests.py
python3 -B inventory.py "$work" | cmp population.jsonl -
c++ -std=c++20 -O2 -ffp-contract=off -Wall -Wextra -Werror -pedantic drive.cpp -o "$work/drive"
cpu=$(python3 -c 'import os; print(min(os.sched_getaffinity(0)))')
taskset -c "$cpu" python3 -B run.py "$work" "$work/logs" --exe "$work/drive"
taskset -c "$cpu" python3 -B run.py "$work" "$work/logs"
```

The last two commands require identical results, including numerical
diagnostics. On a different toolchain pass `--out "$work/other.jsonl"`
to write a distinct result for comparison. A normal solve has a 30 s
watchdog and 4 GiB address-space cap per problem. As a separate memory
safety check, an ASan+UBSan -O0 build with leak detection disabled
and no address-space cap returned identical responses on all 26.
