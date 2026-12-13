# QPLIB v13 repeat: unchanged coverage

[Repeat plan](PLAN-v13.md) · [v13 table](v13.csv) · [v13 evidence](evidence-v13/v13.jsonl.gz)
· [Original v9 run and controls](RESULTS-v9.md)

**v13 passed the same 5 of 14 problems as v9.** The same six groups timed
out and the same three returned `profile_limit`. Neither is a verified
solution; neither establishes an out-of-memory event or infeasibility.
All 14 inputs loaded and matched the original reference audits. One
candidate group ran per case, without retries. No control was rerun.

## Verification

Two passes had the four KKT checks only. Three also passed a supplied
feasible upper bound. The case with a separately constructed zero bound
returned a profile limit. On the five passes the SHA-256 digests of the
concatenated primal/dual vectors matched v9 on all 15 measured trials.
Two returned primals were exactly feasible in the decimal model.

No pass enclosed the optimal value to normalized width ≤1e-6 under the
source convexity assumption. The two finite widths were 2.65e-6 and
4.18e-5; three other passes had no finite enclosure. No contradictory
bounds were detected. [Why these checks differ](README.md#reference-audit).

## Native setup plus first solve

The control and v9 times below are **archived**, not contemporaneous.
All runs used CPU 6 on a shared host. For each mutually verified problem,
divide the reference median by the v13 median over three measured cold
trials. The table gives the median of those ratios; above one favors v13.

| Archived reference | Both | v13 only | Reference only | Neither | v13 faster | Median reference / v13 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| xqp v9 | 5 | 0 | 0 | 9 | 4/5 | 1.037 |
| OSQP direct | 4 | 1 | 1 | 8 | 2/4 | 10.018 |
| PIQP sparse | 4 | 1 | 1 | 8 | 2/4 | 1.751 |
| ProxQP sparse | 3 | 2 | 0 | 9 | 2/3 | 35.820 |

The five v9/v13 ratios were 0.983, 1.027, 1.037, 1.297 and 2.946 in
sorted order. OSQP/v13 was 0.454, 0.608, 19.427 and 67.628; averaging
the middle two gives a large median despite two wins apiece. These small
intersections, separate measurement periods and repeat use of the same
cases do not establish a general speedup or an independent holdout result.

## Replay the recorded comparison

The [candidate-only runner](candidate.py) retained the original bridge,
2 GiB per-process limit, 60 s input cap, 15 s solver-group cap and
[scoring rules](PLAN.md). Header SHA-256:
`ecdb85573ad6dd3e81d548fe0de2360b5fd3be9420ab587e8d1c06388e9978c2`.
From this directory on Linux, standard-library Python 3.12 only:

```sh
python3 -B candidate.py score evidence-v13/v13.jsonl.gz --rows rows.csv > comparison.json
cmp rows.csv v13.csv
gzip -dc evidence-v13/v13.jsonl.gz | sha256sum
sha256sum comparison.json
```

Expected SHA-256:

```
ed655b50560dc0744b9165c25d080cd83068e2a04eeb72ad9681ac26cd34a09f  v13.jsonl
c74d9b5096534295ceee783f7618ad822088ba1c4dcc9f27db60db1869f99967  comparison.json
```
