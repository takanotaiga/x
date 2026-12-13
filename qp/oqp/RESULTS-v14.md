# OQP v14 repeat: faster on matched rows, unchanged coverage

[Repeat plan](PLAN-v14.md) · [Eight candidate groups](v14-groups.csv) ·
[Candidate evidence](evidence-v14/manifest.csv) · [Archived results and controls](RESULTS-v8.md)

**v14 verified the same positions as v8.** Its native time was lower on
1,499 of 1,621 mutual cold passes and 1,610 of 1,617 mutual updates.
Both chain80w groups expired, so **no four-stream timing ratio exists**.
The candidate ran once on CPU 6. v8, OSQP, PIQP and ProxQP times are
archived from a different period on the same shared host. This repeat is
not an independent holdout or a simultaneous timing comparison.

## Coverage and elapsed time

The complete job took about 147 s including compilation and preprocessing.
Summing the four group wall times gave 70.044 s cold and 65.873 s ordered,
including warm-up, worker overhead and checks. These are not native times.
The two 60 s chain80w group deadlines expired before any measured trial
was recorded. The archive retains 4,866 of 5,169 possible trials in each
phase. On crane, one cold row and two updates failed the gap and objective
gates. All failures remain in the denominator.

Macro coverage averages the four stream pass fractions with equal weights.
Startup is ordered position 1, never an update.

| v14 | Macro | Passed / rows | chain80 | chain80w | crane | diesel |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| cold | 74.97% | 1,621/1,723 | 101/101 | 0/101 | 920/921 | 600/600 |
| startup | 75.00% | 3/4 | 1/1 | 0/1 | 1/1 | 1/1 |
| update | 74.95% | 1,617/1,719 | 100/100 | 0/100 | 918/920 | 599/599 |

Cold macro coverage trailed archived OSQP (89.62%) and ProxQP (89.02%).
Update macro coverage matched v8 and exceeded ProxQP (72.94%),
OSQP (72.26%) and PIQP (45.43%). Coverage is not speed.

## Matched native timings

Each cell is the median of reference / v14 per-row native times with
v14 wins / paired positions in parentheses. Above one favors v14. The
last row instead divides v14 cold by v14 update, excluding startup.
Only positions passing all checks three times both ways are timed.
A dash means no pair, not zero elapsed time.

| Phase | Reference | chain80 | chain80w | crane | diesel |
| --- | ---: | ---: | ---: | ---: | ---: |
| cold | v8 | 1.623 (95/101) | – | 1.633 (804/920) | 1.934 (600/600) |
| cold | OSQP | 22.916 (101/101) | – | 2.693 (802/811) | 23.903 (600/600) |
| cold | PIQP | 34.460 (78/78) | – | 0.818 (6/62) | 26.097 (584/588) |
| cold | ProxQP | 10.632 (97/98) | – | 4.882 (591/591) | 14.100 (593/593) |
| startup | v8 | 1.626 (1/1) | – | 1.972 (1/1) | 1.578 (1/1) |
| startup | OSQP | 10.776 (1/1) | – | – | 19.880 (1/1) |
| startup | PIQP | 36.642 (1/1) | – | – | 26.275 (1/1) |
| startup | ProxQP | 95.988 (1/1) | – | – | 95.221 (1/1) |
| update | v8 | 1.675 (96/100) | – | 1.980 (915/918) | 2.538 (599/599) |
| update | OSQP | 76.327 (100/100) | – | 1.000 (404/808) | 46.506 (598/599) |
| update | PIQP | 457.340 (77/77) | – | 0.730 (4/62) | 101.363 (581/587) |
| update | ProxQP | 154.547 (98/98) | – | 0.178 (37/862) | 69.373 (598/598) |
| update | v14 cold | 13.563 (100/100) | – | 1.075 (675/918) | 5.565 (597/599) |

On crane updates v14 split the 808 paired comparisons with OSQP evenly.
It beat ProxQP on just 37/862 and PIQP on 4/62. Large ratios on chain80
and diesel do not carry over to crane; the PIQP comparison there covers
only a small fraction of the 920 updates.

| Phase | Reference | Both | v14 only | Ref. only | Neither | v14 faster |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| cold | v8 | 1621 | 0 | 0 | 102 | 1499/1621 |
| cold | OSQP | 1512 | 109 | 72 | 30 | 1503/1512 |
| cold | PIQP | 728 | 893 | 0 | 102 | 668/728 |
| cold | ProxQP | 1282 | 339 | 97 | 5 | 1281/1282 |
| startup | v8 | 3 | 0 | 0 | 1 | 3/3 |
| startup | OSQP | 2 | 1 | 1 | 0 | 2/2 |
| startup | PIQP | 2 | 1 | 0 | 1 | 2/2 |
| startup | ProxQP | 2 | 1 | 0 | 1 | 2/2 |
| update | v8 | 1617 | 0 | 0 | 102 | 1610/1617 |
| update | OSQP | 1507 | 110 | 3 | 99 | 1102/1507 |
| update | PIQP | 726 | 891 | 0 | 102 | 662/726 |
| update | ProxQP | 1558 | 59 | 2 | 100 | 733/1558 |

## Complete ordered streams

Median total native milliseconds, including the initial setup and solve.
Sum each full measured pass first, then take the median. This is not a sum
of per-position medians. A total is withheld unless every position passed.

| Sequence | v14 | v8 | OSQP | PIQP | ProxQP |
| --- | ---: | ---: | ---: | ---: | ---: |
| chain80 | 8.035 | 55.825 | 1665.488 | – | – |
| chain80w | – | – | – | – | – |
| crane | – | – | – | – | – |
| diesel | 3.774 | 7.223 | 51.329 | – | – |

Only chain80 and diesel qualified for a complete stream comparison
with v8 and OSQP. Neither PIQP nor ProxQP had a complete stream.

## Offline replay

The v14 header SHA-256 was
`8ba5c068eaa84e08b670de7f6f434283d9520415afb9ba14b161b35fd0c8f3bd`.
From this directory with standard-library Python 3.12, both sets of
archived evidence and no source matrices:

```sh
python3 -B candidate.py restore evidence-v14/manifest.csv evidence.jsonl
python3 -B candidate.py score evidence-v14/manifest.csv \
    --rows rows.csv --groups groups.csv > comparison.json
cmp groups.csv v14-groups.csv
sha256sum evidence-v14/manifest.csv groups.csv evidence.jsonl rows.csv comparison.json
```

All 11 gzip shards together are 586,873 bytes. SHA-256 values:

```
5900991633d52f60d7381edab85663b23eb2a10cecdddf65ceb59c211f6059e9  evidence-v14/manifest.csv
9709051c43af32a72161e81199fb8b4bc44e29c5692bfd376f3c70d2ba6a741b  groups.csv
ac083085dc6770dac099a88b165dbf9e28395e2b172329ec46440918c159d2ef  evidence.jsonl
3786eb163c9b8c5950ac75bdb4404e66389b54f643f8493ad283187838e1eb92  rows.csv
2ee1b349fe9074e310feafde7a7d5e4a8367dd88fb3b1b7f9fc82781d3512470  comparison.json
```
