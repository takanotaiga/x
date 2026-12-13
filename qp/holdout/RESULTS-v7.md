# Frozen v7 follow-up: candidate only

[96 new groups](v7-xqp.csv) · [Smoke](evidence/smoke-v7.jsonl.gz) ·
[Rest](evidence/rest-v7.jsonl.gz) · [First run and controls](RESULTS.md)

**v7 verified 47/96, the same count as v6.** The two revisions had
46 passes in common. v7 was faster on 33 of those 46 (median v6/v7:
1.40×), but on the 28 cases that both v7 and PIQP verified, v7 was faster
on only 11 (median PIQP/v7: 0.732×).

Before the v7 freeze, its developer received v5 first-tier aggregate
coverage and a qualitative report of higher-tier dropoff, but no individual
results or v6 comparisons. There was no case-level tuning.
This is a **third pass on the same cases**, not an independent holdout.
After [the v6 pass](RESULTS-v6.md) finished, xqp alone ran again
on the same CPU with the same [protocol](SCORING.md), inputs, wall limits,
2 GiB address space, warm-up, three cold repetitions, solver adapter and
five gates. No control was rerun. Direct timing comparisons therefore span
different periods on a shared machine. There is no per-instance selection.

## Number of problems passing every check

| Subset | N cases | xqp v7 | v5 | OSQP | PIQP | ProxQP |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| All | 96 | 47 | 27 | 23 | 43 | 15 |
| 257–1,000 | 31 | 24 | 21 | 8 | 16 | 10 |
| 1,001–5,000 | 33 | 15 | 4 | 11 | 14 | 5 |
| 5,001–20,000 | 23 | 6 | 0 | 1 | 10 | 0 |
| 20,001–100,000 | 9 | 2 | 2 | 3 | 3 | 0 |
| Diagonal P | 45 | 22 | 12 | 13 | 22 | 8 |
| Coupled P | 51 | 25 | 15 | 10 | 21 | 7 |
| Excluding LISWET | 84 | 43 | 27 | 23 | 37 | 15 |
| Within skyline proxy cap | 87 | 46 | 27 | 22 | 41 | 15 |
| Above skyline proxy cap | 9 | 1 | 0 | 1 | 2 | 0 |

The 49 misses comprise 35 timeouts, four iteration limits, four profile
limits and six numerical gate failures. Three failed the objective test
alone and three failed both gap and objective tests. Compared with v6,
one timeout became a verified result and one verified result timed out.
Neither revision can be treated as a strict improvement in coverage.

## Native time on mutual passes

The medians below are of per-instance ratios of native setup + first solve;
values above one favor v7. All non-passing groups remain in coverage.

| Reference | Both | v7 only | Reference only | Neither | Faster v7 | Median ref/v7 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| osqp | 18 | 29 | 5 | 44 | 10/18 | 1.25× |
| piqp | 28 | 19 | 15 | 34 | 11/28 | 0.732× |
| proxqp | 14 | 33 | 1 | 48 | 14/14 | 4.84× |
| xqp v5 | 27 | 20 | 0 | 49 | 22/27 | 1.57× |

## Preselected growth comparisons

Larger / smaller. KKT counts structural nonzeros in one triangle; profile is
the old all-row skyline proxy, not measured fill. A dash means the solver
did not verify both endpoints. See the [original run](RESULTS.md) for N and
the matching control ratios.

| Family endpoints | KKT | Profile | v7 | v5 |
| --- | ---: | ---: | ---: | ---: |
| CVXQP1_M → CVXQP1_L | 10× | 99.7× | – | – |
| CVXQP2_M → CVXQP2_L | 10× | 99.6× | – | – |
| CVXQP3_M → CVXQP3_L | 10× | 99.7× | – | – |
| QGROW7 → QGROW22 | 3.09× | 3.29× | 3.44× | 3.37× |
| QSCFXM1 → QSCFXM3 | 2.82× | 2.84× | – | – |
| QSCTAP1 → QSCTAP3 | 5.26× | 21.3× | – | – |
| QSHIP04S → QSHIP12S | 3.71× | 10.6× | – | – |
| QSHIP04L → QSHIP12L | 7.14× | 19.2× | – | – |
| CONT-050 → CONT-200 | 16.2× | 67.2× | – | – |
| CONT-101 → CONT-201 | 3.99× | 7.99× | – | – |

Only QGROW verified both endpoints. The 3.44× timing growth there does
not establish a scaling law. Just one of the nine cases above the v5
skyline cap verified, unchanged from v6. Overall the new revision verified
eight of the 32 problems with more than 5,000 variables.

## Reproduce

Run this in `qp/holdout` with the included trial logs (standard library only):

```sh
python3 -B candidate.py score \
  --original evidence/smoke-v5.jsonl.gz evidence/rest-v5.jsonl.gz \
  --new evidence/smoke-v7.jsonl.gz evidence/rest-v7.jsonl.gz > score-v7.json
```

To remeasure, first follow the [v5 protocol](SCORING.md) with its header.
Then from the repo root, using the v7 header and the same files, CPU and
packages as the first run:

```sh
digest=c3edbebe5e3beb5b11a795742bb867c5850d8ba1916ae7a662bbef8778c07b2b
for stage in synthetic smoke rest; do
    python3 -B qp/holdout/candidate.py run --cpu 6 --header qp/qp.hpp --sha256 "$digest" \
        --archive "$archive" --objectives "$objectives" --stage "$stage" \
        --output "$stage-v7.csv" --raw "$stage-v7.jsonl" || exit 1
done
python3 -B qp/holdout/candidate.py score --original smoke.jsonl rest.jsonl \
    --new smoke-v7.jsonl rest-v7.jsonl > score-v7.json
```

The candidate entry point narrows the unchanged runner's solver loop.
The scorer requires one new xqp group per case, no new controls, matching
converted dimensions and structure counts, and identical run metadata except
for the solver header and compiled bridge. The comparison links to the
[original tool hashes](RESULTS.md). SHA-256 values specific to this pass:

```
c3edbebe5e3beb5b11a795742bb867c5850d8ba1916ae7a662bbef8778c07b2b  qp.hpp
6a9d9e98e5e170a3d3d8e0f3ba284fbd565864cb0c2662e9110378b51f67d1a5  bridge.so
68fc640d38c8dbdb4ed2c99fc414de716fccef6a9631caf3f5bba304167f7de9  candidate.py
89b4ecc722a63ea4b51d35033b3c4f00a3c39ca6fd4b19229bf4fd147bcbaaf4  v7-xqp.csv
02d5447bfb927c6f476c5f775f9a0e06b6c70ca878ea7dbf8f1b45b0ae34ed2b  evidence/smoke-v7.jsonl.gz
bfa4b9819ef96ba133b0af6a5805e70f42a95c05f5ebc038c0e74f4c3eeb0649  evidence/rest-v7.jsonl.gz
29691e333019343b4f8f6f87591dbd7c3718688f4cdcf8f8cf44228ca76bdcf3  smoke-v7.jsonl
90bac498ae84b496651933d6c4af7586e0ef323665c0016161c65dde90ee58d6  rest-v7.jsonl
34d8cf41863cce99b87e20ea107267dee850c4baddf9c06c7d791cad05c75d03  score-v7.json
```
