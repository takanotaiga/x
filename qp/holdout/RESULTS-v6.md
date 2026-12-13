# Frozen v6 follow-up: candidate only

[96 new groups](v6-xqp.csv) · [Smoke](evidence/smoke-v6.jsonl.gz) ·
[Rest](evidence/rest-v6.jsonl.gz) · [First run and controls](RESULTS.md)

**v6 verified 47/96, retaining all 27 v5 passes and adding 20.**
PIQP verified 43/96. v6 was faster on only 10 of the 28 mutual passes.
The higher pass count is not evidence of a general timing advantage.

The v6 header was frozen before its developer received any outcome from
the 96-problem split. This is a **second pass on the same cases**, not a second
independent holdout. After the original run finished, xqp alone ran again
on the same CPU with the same [protocol](SCORING.md), inputs, wall limits,
2 GiB address space, warm-up, three cold repetitions, solver adapter and
five gates. No control was rerun. Direct timing comparisons therefore span
different periods on a shared machine. There is no per-instance selection.

## Number of problems passing every check

| Subset | N cases | xqp v6 | v5 | OSQP | PIQP | ProxQP |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| All | 96 | 47 | 27 | 23 | 43 | 15 |
| 257–1,000 | 31 | 23 | 21 | 8 | 16 | 10 |
| 1,001–5,000 | 33 | 16 | 4 | 11 | 14 | 5 |
| 5,001–20,000 | 23 | 6 | 0 | 1 | 10 | 0 |
| 20,001–100,000 | 9 | 2 | 2 | 3 | 3 | 0 |
| Diagonal P | 45 | 22 | 12 | 13 | 22 | 8 |
| Coupled P | 51 | 25 | 15 | 10 | 21 | 7 |
| Excluding LISWET | 84 | 43 | 27 | 23 | 37 | 15 |
| Within skyline proxy cap | 87 | 46 | 27 | 22 | 41 | 15 |
| Above skyline proxy cap | 9 | 1 | 0 | 1 | 2 | 0 |

The 49 misses comprise 32 group timeouts, six iteration limits, six profile
limits and five reported solutions that failed verification. Of these five,
three missed only the objective gate and two missed both objective and gap.
Of the 20 additions, 12 had timed out in v5, seven had reached its iteration
limit and one had hit a profile limit.

## Native time on mutual passes

The medians below are of per-instance ratios of native setup + first solve;
values above one favor v6. All non-passing groups remain in coverage.

| Reference | Both | v6 only | Reference only | Neither | Faster v6 | Median ref/v6 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| osqp | 17 | 30 | 6 | 43 | 9/17 | 1.11× |
| piqp | 28 | 19 | 15 | 34 | 10/28 | 0.465× |
| proxqp | 13 | 34 | 2 | 47 | 10/13 | 2.44× |
| xqp v5 | 27 | 20 | 0 | 49 | 16/27 | 1.24× |

## Preselected growth comparisons

Larger / smaller. KKT counts structural nonzeros in one triangle; profile is
the old all-row skyline proxy, not measured fill. A dash means the solver
did not verify both endpoints. See the [original run](RESULTS.md) for N and
the matching control ratios.

| Family endpoints | KKT | Profile | v6 | v5 |
| --- | ---: | ---: | ---: | ---: |
| CVXQP1_M → CVXQP1_L | 10× | 99.7× | – | – |
| CVXQP2_M → CVXQP2_L | 10× | 99.6× | – | – |
| CVXQP3_M → CVXQP3_L | 10× | 99.7× | – | – |
| QGROW7 → QGROW22 | 3.09× | 3.29× | 6.85× | 3.37× |
| QSCFXM1 → QSCFXM3 | 2.82× | 2.84× | – | – |
| QSCTAP1 → QSCTAP3 | 5.26× | 21.3× | – | – |
| QSHIP04S → QSHIP12S | 3.71× | 10.6× | – | – |
| QSHIP04L → QSHIP12L | 7.14× | 19.2× | – | – |
| CONT-050 → CONT-200 | 16.2× | 67.2× | – | – |
| CONT-101 → CONT-201 | 3.99× | 7.99× | – | – |

Only QGROW verified both endpoints in either revision. The above-cap
subset improved from zero to one pass, while 19 of the 20 new passes were
within the old proxy cap. These data do not isolate the sparse factorization
from the other [v6 changes](../V6.md) or establish asymptotic scaling.

## Reproduce

Run this in `qp/holdout` with the included trial logs (standard library only):

```sh
python3 -B candidate.py score \
  --original evidence/smoke-v5.jsonl.gz evidence/rest-v5.jsonl.gz \
  --new evidence/smoke-v6.jsonl.gz evidence/rest-v6.jsonl.gz > score-v6.json
```

To remeasure, first follow the [v5 protocol](SCORING.md) with its header.
Then from the repo root, using the v6 header and the same files, CPU and
packages as the first run:

```sh
digest=c89e50b2d9498abf2cd88dde81ef0f11dc817c4e14764cc72fae995b583cc38e
for stage in synthetic smoke rest; do
    python3 -B qp/holdout/candidate.py run --cpu 6 --header qp/qp.hpp --sha256 "$digest" \
        --archive "$archive" --objectives "$objectives" --stage "$stage" \
        --output "$stage-v6.csv" --raw "$stage-v6.jsonl" || exit 1
done
python3 -B qp/holdout/candidate.py score --original smoke.jsonl rest.jsonl \
    --new smoke-v6.jsonl rest-v6.jsonl > score-v6.json
```

The candidate entry point narrows the unchanged runner's solver loop.
The scorer requires one new xqp group per case, no new controls, matching
converted dimensions and structure counts, and identical run metadata except
for the solver header and compiled bridge. The comparison links to the
[original tool hashes](RESULTS.md). SHA-256 values specific to this pass:

```
c89e50b2d9498abf2cd88dde81ef0f11dc817c4e14764cc72fae995b583cc38e  qp.hpp
907afe31a9a3c3be87866b35a7630e45ba0fd88e9233447503da6c0abb88888e  bridge.so
68fc640d38c8dbdb4ed2c99fc414de716fccef6a9631caf3f5bba304167f7de9  candidate.py
773b01ef7f9dca142b29685ea13d9f06e476ade470fb96155376d8ff87a01c75  v6-xqp.csv
8b60f91c8da4b2475e350e12b58acefce7d3598908e5261e15d0581c44af8b1f  evidence/smoke-v6.jsonl.gz
22394ea886e670b405429db190864d8de068a323726476e6082565f59b2c14e5  evidence/rest-v6.jsonl.gz
886c1359ecd0ac6aabe1aff3ea759d8d6c9dd598b47a4aaa43a5cc3d5f500855  smoke-v6.jsonl
9b64852f1586f51f253eb0ebf68d581d032f64bc4199c0d86cdb3730b62a0173  rest-v6.jsonl
06bf5678b290635cf3c6cdb19291d68d51727ec2a3ce4a2be56de612c11a7da8  score-v6.json
```
