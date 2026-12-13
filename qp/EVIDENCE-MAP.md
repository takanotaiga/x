# Where verification stopped

The journals separate **expired wall budgets**, **solver-reported limits**
and **returned solutions that failed checks**. No journal here reports an
explicit out-of-memory failure. A `profile_limit` is a solver cutoff, not
evidence that the 2 GiB process address-space limit was reached. A timeout
covers a group, including warm-up and checking. It does not identify the
slow operation, establish infeasibility or measure a single solve.

These are different frozen xqp versions, budgets and units. Do not pool
the three benchmarks or interpret the sequence as a performance trend.
Each item below must pass all three measured repetitions. “Control pass”
means at least one of OSQP, PIQP or ProxQP verified that item, not a
fourth solver or a timing baseline.

## Maros–Mészáros: 96 cases, same split on each pass

[Protocol](holdout/SCORING.md) · [v5](holdout/RESULTS.md) ·
[v6](holdout/RESULTS-v6.md) · [v7](holdout/RESULTS-v7.md)

| xqp | Pass | Wall cap | Profile limit | Iteration limit | Failed checks |
| --- | ---: | ---: | ---: | ---: | ---: |
| v5 | 27 | 43 | 9 | 16 | 1 |
| v6 | 47 | 32 | 6 | 6 | 5 |
| v7 | 47 | 35 | 4 | 4 | 6 |

The group limits were 2/4/6/10 s by size tier. Controls ran alongside v5
only. Of v7's 49 misses, 19 had a control pass: 16 wall expirations,
one iteration limit and two failed checks. Three of the six check failures
missed only the reference objective; three missed both gap and objective.

The nine cases above the original skyline proxy went from nine profile
limits in v5 to four profile limits, three timeouts, one gate failure
and one pass in v7. **Removing a cutoff is not equivalent to solving a
case.** All four v7 profile limits had 79,982–810,888 lower-triangle
structural KKT entries. The 35 timeouts spanned 6,533–1,143,751 entries,
overlapping the passes (2,657–70,200). These are input counts, not observed
factor fill, workspace or row-degree histograms.

## OQP v8: four ordered streams

[Protocol](oqp/PLAN.md) · [Results](oqp/RESULTS-v8.md)

| Phase | Pass / rows | Mean stream coverage | Incomplete at cap | Failed checks |
| --- | ---: | ---: | ---: | ---: |
| Cold | 1,621/1,723 | 75.0% | 101 | 1 |
| Ordered startup | 3/4 | 75.0% | 1 | 0 |
| Ordered updates | 1,617/1,719 | 74.9% | 100 | 2 |

All incomplete rows came from **two** 60 s chain80w group timeouts,
one cold and one ordered, not 202 separately timed-out solves. Neither
recorded a measured xqp trial. A control passed 98/101 cold and only
1/100 update positions there. Both chain streams had 240 variables and
57,600 Hessian nonzeros. With bounds included, chain80 had 240 constraint
nonzeros versus 84,608 for chain80w (709 extra general rows). This is a
structural contrast, not a causal diagnosis.

No xqp profile or other non-solved status was recorded. All three failed
checks were gap plus objective on crane. Even on its 918 mutually verified
positions, updates beat cold solves only 260 times (median cold/update
0.887). No four-stream speed ratio exists because chain80w is missing.

## QPLIB v9: 14 cases, 15 s per solver group

[Protocol](fresh/PLAN.md) · [Results](fresh/RESULTS-v9.md)

| xqp outcome | Cases | Variables | Constraint rows incl. bounds | Constraint nonzeros |
| --- | ---: | ---: | ---: | ---: |
| Pass | 5 | 13,870–39,204 | 10,809–19,602 | 14,400–48,004 |
| Wall cap | 6 | 1,546–40,400 | 2,323–80,600 | 11,793–280,003 |
| Profile limit | 3 | 34,552–250,997 | 87,535–501,495 | 242,887–1,498,996 |

Ranges are independent extrema, not inferred cutoffs. All three box-only
cases passed, versus two of 11 with general rows. Two wall expirations
and none of the profile limits had a control pass. No other xqp status
or failed numerical gate was recorded.

**Numerical coverage is not a certificate.** Two passes were KKT-only,
three also passed supplied upper bounds, and none used the constructed
zero bound. Two returned primals were exactly feasible. No xqp pass enclosed
the optimal value at relative width ≤1e-6: two widths exceeded the threshold
and three lacked a finite enclosure. Enclosure was reported separately,
not used as an additional reason to reject a numerical pass.

## Reproduce from the archived journals

From the repository root, Python 3.12 standard library only:

```sh
python3 -B -I qp/evidence_map.py > map.json
sha256sum map.json
```

Expected SHA-256:
`dab3ef34dbd53bd42ff0f6b9dac3126c02229ade6fb6ab8aaf70400fb35b9f86`.
The [script](evidence_map.py) checks the archive set, reuses each suite's
scorer, and emits per-solver buckets, detailed statuses and observed shapes.
Absent buckets mean zero. It reads no source matrices and runs no solver.
