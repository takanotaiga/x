# Frozen v5: all 96 larger Maros–Mészáros problems

[Protocol](SCORING.md) · [All 384 solver groups](v5.csv) ·
[Smoke trials](evidence/smoke-v5.jsonl.gz) · [Remaining trials](evidence/rest-v5.jsonl.gz)

**xqp v5 verified 27/96, fewer than PIQP’s 43/96.** Its 21/31 on the
smallest tier fell to 6/65 above 1,000 variables. The 1.03× paired median
against OSQP covers just 11 problems, not the full split.

## Correctness first

The four smoke cases count once, alongside the other 92. All solvers used
1e-7 tolerances. A pass needs solved status and all five independent
[original-coordinate errors](../PUBLIC.md) ≤ 1e-6 on **each** of three cold
runs. The remaining rows below the size tiers overlap; they are not additional tests.

| Subset | Cases | xqp | OSQP | PIQP | ProxQP |
| --- | ---: | ---: | ---: | ---: | ---: |
| All | 96 | 27 | 23 | 43 | 15 |
| 257–1,000 | 31 | 21 | 8 | 16 | 10 |
| 1,001–5,000 | 33 | 4 | 11 | 14 | 5 |
| 5,001–20,000 | 23 | 0 | 1 | 10 | 0 |
| 20,001–100,000 | 9 | 2 | 3 | 3 | 0 |
| Diagonal P | 45 | 12 | 13 | 22 | 8 |
| Coupled P | 51 | 15 | 10 | 21 | 7 |
| Excluding LISWET | 84 | 27 | 23 | 37 | 15 |
| Within skyline proxy cap | 87 | 27 | 22 | 41 | 15 |
| Above skyline proxy cap | 9 | 0 | 1 | 2 | 0 |

| Solver | Timeout | Non-solved status | Failed numerical gates | Other |
| --- | ---: | ---: | ---: | ---: |
| xqp | 43 | 25 | 1 | 0 |
| osqp | 29 | 44 | 0 | 0 |
| piqp | 10 | 1 | 42 | 0 |
| proxqp | 76 | 1 | 4 | 0 |

The 2/4/6/10 s tier limits cover each entire four-call group, including one
discarded warm-up, worker overhead and validation. The per-process address
space cap was 2 GiB. A timeout is a budget miss, not a convergence verdict.
The CSV reports maximum errors per group and retains failures. Non-solved
statuses take precedence over numerical gates. Of xqp’s non-solved statuses,
16 were iteration limits and nine were profile limits. Its one numerical
miss was HUES-MOD: xqp, PIQP and ProxQP all had normalized objective
differences near 6.49e-6 against the published value despite passing the
other four checks. These remain failures. PIQP also missed 36 problems on
the normal-cone check alone, which is not a product-complementarity test.

## Conditional native time

Use each problem's median of three native setup + first-solve times.
Sparse format conversion, file decoding, compilation, process launch,
binding overhead and verification are not in that timer. ProxQP also omits
allocating the empty solver. Timings enter a ratio **only when both pass**;
values over 1 favor xqp. A failed or incomplete group gets no time credit.

| Control | Both | xqp only | Control only | Neither | Faster xqp | Median control/xqp |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| osqp | 11 | 16 | 12 | 57 | 6/11 | 1.03× |
| piqp | 17 | 10 | 26 | 43 | 5/17 | 0.286× |
| proxqp | 12 | 15 | 3 | 66 | 10/12 | 1.69× |

## Does size alone explain scaling?

Growth = larger / smaller within the ten preselected families. KKT is
the structural lower triangle count after input conversion. Profile is
the all-row skyline **proxy**, not measured fill. The last four columns are
native time growth; a dash means the solver did not verify both endpoints.

| Family endpoints | N | KKT | Profile | xqp | OSQP | PIQP | ProxQP |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| CVXQP1_M → CVXQP1_L | 10× | 10× | 99.7× | – | – | – | – |
| CVXQP2_M → CVXQP2_L | 10× | 10× | 99.6× | – | – | – | – |
| CVXQP3_M → CVXQP3_L | 10× | 10× | 99.7× | – | – | – | – |
| QGROW7 → QGROW22 | 3.14× | 3.09× | 3.29× | 3.37× | – | 1.8× | – |
| QSCFXM1 → QSCFXM3 | 3× | 2.82× | 2.84× | – | – | – | – |
| QSCTAP1 → QSCTAP3 | 5.17× | 5.26× | 21.3× | – | – | 4.82× | – |
| QSHIP04S → QSHIP12S | 1.9× | 3.71× | 10.6× | – | – | – | – |
| QSHIP04L → QSHIP12L | 2.56× | 7.14× | 19.2× | – | – | – | – |
| CONT-050 → CONT-200 | 15.6× | 16.2× | 67.2× | – | – | – | – |
| CONT-101 → CONT-201 | 3.96× | 3.99× | 7.99× | – | – | – | – |

Only one family supplied two verified xqp timings. A 10× rise in CVXQP
nonzeros corresponds to about 100× more skyline slots. All nine problems
above the 24 Mi-double proxy cap returned xqp profile limits. Within the
cap xqp still missed 60 cases, so profile size alone does not explain the
outcome. All nine cases in the largest tier have diagonal P, and 12/23
in the preceding tier come from LISWET. The data do not establish a
general scaling law.

## Re-score or reproduce

No solver or archive needed for this check. From this directory:

```sh
python3 -B score.py evidence/smoke-v5.jsonl.gz evidence/rest-v5.jsonl.gz > score-v5.json
gzip -dc evidence/smoke-v5.jsonl.gz | sha256sum
gzip -dc evidence/rest-v5.jsonl.gz | sha256sum
```

The score includes every gate failure, paired counts and medians by stratum,
and all ten growth contrasts. For individual classifications add
`--cases cases.jsonl`. To rerun the solvers use [the protocol](SCORING.md).
The trial logs preserve measurement order, have no matrix data, and were
compressed with `gzip -n -9`. A new run need not give identical timings,
deadlines or binary hashes. The machine was shared.

* x86_64, pinned logical CPU 6, single-threaded BLAS, Python 3.12.16.
* g++ (Debian 14.2.0-19) 14.2.0, `-std=c++20 -O3 -Wall -Wextra -Werror -pedantic -ffp-contract=off -fPIC -shared`.
* NumPy 2.5.5, SciPy 1.18.1, OSQP 1.1.3 direct, PIQP 0.8.1 sparse,
  ProxSuite 0.8.4 sparse ProxQP. See both log headers and the pinned adapters for settings.

SHA-256 of inputs, tools, artifacts and decompressed logs for this run:

```
136f694405e2abd4ada4c7ab91599291a11f724710b61c123ba941ab39383910  mm.zip
cde81a616bbcb6379190ce845295be034c6676ca247e4484d5d8b7ead0daf4ce  00README.QP
3c7444b4cbc72f764dc9e9ebd420d14d7c97245a6a1340320e80c9bea29ba832  qp.hpp
a40765b9c9671e404943579035632b51149b33f3593b68dec19d55e69e990fb7  public.py
0237d7fc626028aeaa89defa16ae40cf6ea7b2eda66497f374bc93835573c723  compare.py
9e4620952c1444c4d58d93deb4a0f20f7aa87d8cdf99dd7f357b86420d631881  cases.py
b93b48c66c78664c4a3385668a5e275285ee77d7e1cd936bd8c38e30de3c1293  bridge.cpp
a2d773931b684580f903da3bb2c0a1986e1e017dc71abb34936466272ce04eeb  bridge.so
a04438e86d5841729d63a86653801fddc497f6eeb59ade968f64774e5a6b63f9  run.py
6f1347dc2e1695938617fc5130040eaf8905f0b0d080379cd8042289ea347b66  plan.py
ad7c981ceddaf440e7a3d8e338614aaada860b84049ea00aac141f4f6539ccee  inventory.csv
ec46966192816e962b7680536859fd609317a13f8c95f288aa69438a7b19da27  score.py
dc8dc3f07958c205f00a0cf6f54c09f9b7efa40d5a364133b8db8a80cb3683cf  v5.csv
2b868454970fdbec882ab7abc26cf786f0e4f1aa5c46e4762cc55f49055f5ff0  evidence/smoke-v5.jsonl.gz
9ba23b898cbccf68b610a6ab931b660a595c2a51458fc29eb51dad5680385fa8  evidence/rest-v5.jsonl.gz
dae1388b125c44ce32eeac5b75c88a74ebbd9628f095f5bf68683b64327e3db3  smoke.jsonl
451fd592b72a72dea48590c88d953631765a53479d5219cc3d9050448d863e5e  rest.jsonl
874a7429913246cb8cf1e1f86a1422776b7f65c90a20f2fa44eb7f95769d8351  score-v5.json
```
