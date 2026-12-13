# OQP v8: four sequences, cold and ordered

[Registered plan](PLAN.md) · [Compact CSV](v8-groups.csv) · [Raw evidence index](evidence-v8/manifest.csv)

**xqp led the registered update coverage metric (74.9%) but not cold
coverage (75.0% vs OSQP 89.6%).** It timed out on chain80w in both
phases. Consequently no four-sequence timing ratio comparing xqp with
a control exists under this protocol. The pooled xqp pass fractions,
1,621/1,723 cold and 1,617/1,719 updates, give a different impression
because each chain contributes far fewer rows than crane or diesel.

## All-row coverage

Macro is the arithmetic mean of the four within-sequence pass fractions.
Pooled gives each row equal weight, so crane and diesel dominate. Ordered
startup is reported separately from the 1,719 updates. A pass requires
solved status and all five checks at 1e-6 on all three measured trials.

| Phase | Solver | Macro | Pooled | chain80 | chain80w | crane | diesel |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| cold | xqp | 75.0% | 1621/1723 | 101/101 | 0/101 | 920/921 | 600/600 |
| cold | OSQP | 89.6% | 1584/1723 | 101/101 | 71/101 | 812/921 | 600/600 |
| cold | PIQP | 45.5% | 728/1723 | 78/101 | 0/101 | 62/921 | 588/600 |
| cold | ProxQP | 89.0% | 1379/1723 | 98/101 | 97/101 | 591/921 | 593/600 |
| update | xqp | 74.9% | 1617/1719 | 100/100 | 0/100 | 918/920 | 599/599 |
| update | OSQP | 72.3% | 1510/1719 | 100/100 | 1/100 | 810/920 | 599/599 |
| update | PIQP | 45.4% | 726/1719 | 77/100 | 0/100 | 62/920 | 587/599 |
| update | ProxQP | 72.9% | 1560/1719 | 98/100 | 0/100 | 864/920 | 598/599 |
| startup | xqp | 75.0% | 3/4 | 1/1 | 0/1 | 1/1 | 1/1 |
| startup | OSQP | 75.0% | 3/4 | 1/1 | 1/1 | 0/1 | 1/1 |
| startup | PIQP | 50.0% | 2/4 | 1/1 | 0/1 | 0/1 | 1/1 |
| startup | ProxQP | 50.0% | 2/4 | 1/1 | 0/1 | 0/1 | 1/1 |

| Phase | Solver | Incomplete | Not solved | Failed checks |
| --- | ---: | ---: | ---: | ---: |
| cold | xqp | 101 | 0 | 1 |
| cold | OSQP | 0 | 109 | 30 |
| cold | PIQP | 101 | 0 | 894 |
| cold | ProxQP | 0 | 8 | 336 |
| update | xqp | 100 | 0 | 2 |
| update | OSQP | 0 | 110 | 99 |
| update | PIQP | 100 | 0 | 893 |
| update | ProxQP | 100 | 5 | 54 |
| startup | xqp | 1 | 0 | 0 |
| startup | OSQP | 0 | 1 | 0 |
| startup | PIQP | 1 | 0 | 1 |
| startup | ProxQP | 1 | 0 | 1 |

Five of the 32 groups did not complete. The archive retains
39,860 of 41,352 possible measured trials. A partial group gets credit
only for rows with three measured trials that all pass. A zero record count
means no measured trial was recorded before the deadline, which includes
the initial discarded pass. The 23 recorded trials in the interrupted
ProxQP group are all from the first measured pass; none has two repeats.

| Group | Status | Recorded trials | Expected |
| --- | ---: | ---: | ---: |
| cold/chain80w/piqp | timeout | 0 | 303 |
| cold/chain80w/xqp | timeout | 0 | 303 |
| ordered/chain80w/piqp | timeout | 0 | 303 |
| ordered/chain80w/proxqp | timeout | 23 | 303 |
| ordered/chain80w/xqp | timeout | 0 | 303 |

## Cold versus ordered updates

Each cell is the median of **cold / update** native time ratios over the
same rows 2 onward that passed both ways, with faster updates / paired
rows in parentheses. Greater than 1 favors updating. Macro is the geometric
mean of the four sequence medians, undefined (–) if any one is missing.

| Solver | Macro | chain80 | chain80w | crane | diesel |
| --- | ---: | ---: | ---: | ---: | ---: |
| xqp | – | 13.6× (99/100) | – | 0.887× (260/918) | 4.23× (595/599) |
| OSQP | 2.48× | 4.28× (92/100) | 1.13× (1/1) | 2.76× (721/786) | 2.83× (598/599) |
| PIQP | – | 1.04× (51/77) | – | 1.18× (53/62) | 1.44× (564/587) |
| ProxQP | – | 0.957× (38/97) | – | 29.2× (556/560) | 1.17× (467/592) |

## Control comparisons

Use **control / xqp** for each verified pair. Greater than 1 favors xqp.
A timing number in a sequence cell never represents the failed rows.
Parentheses show xqp wins / eligible pairs; no tied timing counts as a win.

| Phase | Reference | Macro | chain80 | chain80w | crane | diesel |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| cold | OSQP | – | 14× (101/101) | – | 1.7× (807/811) | 11.9× (600/600) |
| cold | PIQP | – | 20.6× (78/78) | – | 0.526× (0/62) | 13.3× (579/588) |
| cold | ProxQP | – | 6.44× (97/98) | – | 3.09× (591/591) | 7.19× (591/593) |
| update | OSQP | – | 38.3× (100/100) | – | 0.434× (183/808) | 17.6× (593/599) |
| update | PIQP | – | 272× (77/77) | – | 0.376× (1/62) | 39× (578/587) |
| update | ProxQP | – | 90.9× (98/98) | – | 0.0885× (19/862) | 26.9× (595/598) |

| Phase | Control | Both | xqp only | Control only | Neither | xqp faster |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| cold | OSQP | 1512 | 109 | 72 | 30 | 1508/1512 |
| cold | PIQP | 728 | 893 | 0 | 102 | 657/728 |
| cold | ProxQP | 1282 | 339 | 97 | 5 | 1279/1282 |
| update | OSQP | 1507 | 110 | 3 | 99 | 876/1507 |
| update | PIQP | 726 | 891 | 0 | 102 | 656/726 |
| update | ProxQP | 1558 | 59 | 2 | 100 | 712/1558 |

The update comparison reverses on crane: xqp was slower on most
paired updates against all three references. In the other two streams
where xqp had timing pairs, the update medians favor xqp. PIQP’s very
small set of eligible crane rows reflects the signed normal-cone gate:
it rejects 859/921 reported cold solutions on that sequence. This metric
is not the complementarity product. Gate choice and group deadlines matter.
A larger ratio over a small paired subset is not a whole-stream result.

Whole ordered stream, median total native milliseconds including initial
setup and solve, **only if all rows pass**:

| Sequence | xqp | OSQP | PIQP | ProxQP |
| --- | ---: | ---: | ---: | ---: |
| chain80 | 55.8 | 1,670 | – | – |
| chain80w | – | – | – | – |
| crane | – | – | – | – |
| diesel | 7.22 | 51.3 | – | – |

The two eligible complete-stream OSQP / xqp ratios are 29.83× for chain80
and 7.11× for diesel. No other complete-stream pair qualifies.

## Verification and reproduction

All 1,723 supplied primal references agreed with the objective and
feasibility tests. Maximum normalized feasibility error was
1.14e-13 and maximum objective error was 3.05e-14. Maximum relative
Hessian skew was 2.53e-17. No reference entered a solver call.
The four ordered streams are not 1,723 independent problem families.

The run used one logical CPU (6) on a shared INTEL(R) XEON(R) PLATINUM 8573C,
Python 3.12.16, g++ (Debian 14.2.0-19) 14.2.0, NumPy 2.5.5,
SciPy 1.18.1, OSQP 1.1.3 direct,
PIQP 0.8.1 sparse and ProxSuite 0.8.4 sparse.
Each solver/sequence/phase had its own process and 2 GiB address-space cap.
Package versions, adapter, bridge and header digests and compiler flags are in the
metadata record. See [instructions](README.md) for synthetic checks, the
frozen solver rerun and timing boundaries.

Recompute from this directory, standard library only. The ordered manifest
covers 45 gzip files; every part is at most 180 KiB. Reassembly
and rescoring reject missing parts, hash drift and trial-order errors.

```sh
python3 -B shards.py restore evidence-v8/manifest.csv evidence.jsonl
python3 -B score.py evidence-v8/manifest.csv --rows rows.csv --groups groups.csv > scores.json
cmp groups.csv v8-groups.csv
sha256sum evidence.jsonl rows.csv scores.json
```

SHA-256 of the external source archive, compact table, index, decompressed
evidence and regenerated outputs from this run:

```
be63749506be9587708d031728e2f39cf6eb1817ef3a4358719b4781570b57f5  source.zip
db6287f53b4813f3b52ec4629445a95e626c2d86d2ea07661839336eead25ffc  v8-groups.csv
f036a2d3a094448a1d1768bdf503be20b8421a6ca056165ba2c0c1caceb23d37  manifest.csv
2407f272e7d608cb149e5daa436729a4c3b050d770871442b2411963ef9b153c  evidence.jsonl
6632e65b6a42185ba285a58744c0f94f1bcff029926fe473d210f4ce29a4aa98  rows.csv
4daef7f91f24769c214e258ffa098d7d950c472475d61652582b5120c0c33ece  scores.json
```
