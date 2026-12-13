# Public benchmark and OSQP sensitivity check

## Maros–Mészáros, first solver snapshot

We evaluated **every one of the 42 problems with n ≤ 256** in the public
[Maros–Mészáros archive](https://github.com/qpsolvers/maros_meszaros_qpbenchmark/tree/afa738d9a66aca7f5ae223034c72f2e9c6866aff).
This is a size-limited development set, not the full 138-instance corpus.
The other 96 instances were not part of the run. This is our own harness,
not the upstream qpbenchmark scoring script. See [all 168 solver rows](public-v4.csv).

**The strong synthetic result did not generalize.** The first measured xqp
revision passed fewer cases than every control, with 15 iteration limits.
On QRECIPE, xqp took 68.3 ms vs 2.54 ms for OSQP. Timing ratios on the
mutually solved subset alone would obscure those failures.

| Solver | Passed / 42 | Failed solver status | Reported solved but failed gates |
|---|---:|---:|---:|
| xqp v4 | 27 | 15 | 0 |
| OSQP 1.1.3 direct | 31 | 9 | 2 |
| PIQP 0.8.1 sparse | 29 | 0 | 13 |
| ProxQP 0.8.4 sparse | 30 | 1 | 11 |

The [v4 header](https://github.com/takanotaiga/x/commit/58df11d) used for both
this section and the interval sweep has SHA-256
`cb989a2bd75e90001eaee4c4095f7154106ea4bc28aef0ce8f94029cb52c374e`.
Use the benchmark scripts and bridge from the commit introducing this report.
See [synthetic setup](BENCHMARK.md) for the machine, Python environment,
compiler flags and timing boundaries. In addition, install
[ProxSuite](https://github.com/Simple-Robotics/proxsuite) 0.8.4 (included
in requirements-bench.txt). Download only data, no solver code from the corpus:

```sh
curl -fsSL https://codeload.github.com/qpsolvers/maros_meszaros_qpbenchmark/zip/afa738d9a66aca7f5ae223034c72f2e9c6866aff -o /tmp/mm.zip
curl -fsSL https://raw.githubusercontent.com/YimingYAN/QP-Test-Problems/master/QPS_Files/00README.QP -o /tmp/00README.QP
taskset -c 7 /tmp/qp-env/bin/python public.py --lib /tmp/bridge.so \
    --archive /tmp/mm.zip --objectives /tmp/00README.QP --limit 256 --repeats 3 > /tmp/public.csv
```

The harness checks the ZIP commit and SHA-256 of the
[original objective table](https://github.com/YimingYAN/QP-Test-Problems/blob/master/QPS_Files/00README.QP).
Each matrix is converted to double precision. The MAT convention uses ±1e20
as infinity, recognized beyond ±9e19. Fully free rows are removed for
everyone. Stored objective offsets are included for verification. Equality
and inequality rows are split for PIQP and ProxQP. No solver receives the
published objective. Three fresh instances per solver follow a discarded
warm-up; solver order rotates. All use absolute and relative tolerances of
1e−7; the OSQP termination interval is 25. Native setup plus first solve is
the main timing, including lazy factorization and excluding format conversion.
ProxQP's internal microsecond timer covers init plus solve but not allocating
the empty solver object. The Python binding column is a cross-check, not
the scored timer. The work column gives xqp working-set steps, ADMM steps,
and factorization count; for controls it is their reported iteration count
on the first measured solve.

A pass requires a solved status and five independent normalized errors at
most 1e−6 on **each** repeat. The CSV includes all failures and the maximum
observed errors. Primal feasibility and stationarity are as defined in the
[synthetic run](BENCHMARK.md). The public test additionally checks:

* ‖Ax − clip(Ax+y,l,u)‖∞ / (1+‖Ax‖∞). This normal-cone test differs from
  product complementarity and can reject interior-point results with small
  complementarity products. It is applied identically to all solvers.
* |f−d| / (1+max(|f|,|d|)), with d = r − xᵀPx/2 − support(y).
  Each upper/lower endpoint is selected by the sign of its multiplier;
  missing endpoints contribute zero here, with signs tested by projection.
* |f−f*| / (1+|f*|), using the rounded published value and f = xᵀPx/2+qᵀx+r.
  This is a numerical check, not a proof of a unique optimizer.

## Termination interval stress test on the synthetic suite

The [cold](intervals-cold.csv) and [warm](intervals-warm.csv) tables record
another full run using the same workload as the first synthetic comparison,
but testing OSQP termination checks every 1, 5, 10 and 25 iterations.
Every group passed the independent verification gates on every run. For
each phase and group, we gave OSQP the **best** of its four native medians.
This favors OSQP by allowing an oracle setting per group and avoids relying
on its default interval. xqp was faster in each of 54 cold and 54 warm
groups. Median paired ratios: **6.54× cold, 19.95× warm**. These are synthetic
numbers; see the failures on public data above.

```sh
taskset -c 7 /tmp/qp-env/bin/python compare.py --sweep --lib /tmp/bridge.so \
    --raw --repeats 5 --updates 5 --seeds 347 881 2027 > /tmp/sweep.jsonl
python3 summarize.py < /tmp/sweep.jsonl > /tmp/intervals.csv
```
