# Real reconstruction: the query location changed the winner

[Protocol](MEASURED32.md) · [Source and preparation](MEASURED32_INSPECTION.md) ·
[Run manifest](measured32-record.json) · [All seed scores](measured32-summary.md) ·
[All 234 method/group aggregates](measured32-aggregates.csv)

On **held-out measured positions**, trusted-finite Rivet beat the fastest
of 12 direct controls in all three seed medians (1.161–1.319×). But it
beat the best of all 14 alternatives, including both queue ablations,
in **only one** of those groups. Outside the bounding box neither
candidate won a single seed median. The checked gate had just two
median wins in nine groups, both by less than 0.4%.

These are exact **first calls on existing binary32 columns**. They are
not file-to-answer or interleaved XYZ results. The checked and
trusted-finite contracts have different obligations: score them only
within their own rows.

| Contract | Queries | Median wins vs direct / all (of 3) | Paired wins vs direct / all (of 21) | Range vs direct | Range vs all |
|:--|:--|--:|--:|--:|--:|
| Checked gate | Held-out | 1 / 1 | 2 / 2 | 0.835–1.004× | 0.835–1.004× |
| Checked gate | In box | 1 / 1 | 3 / 3 | 0.797–1.002× | 0.797–1.002× |
| Checked gate | Exterior | 0 / 0 | 0 / 0 | 0.486–0.694× | 0.486–0.694× |
| Trusted Rivet | Held-out | 3 / 1 | 18 / 9 | 1.161–1.319× | 0.884–1.043× |
| Trusted Rivet | In box | 2 / 2 | 7 / 6 | 0.643–1.178× | 0.643–1.178× |
| Trusted Rivet | Exterior | 0 / 0 | 2 / 2 | 0.308–0.790× | 0.308–0.790× |

Each factor is the smallest applicable control median divided by the
fixed candidate median for one seed (seven queries). A value above 1
favors the candidate. The direct sets contain eight checked controls
or twelve trusted controls, respectively. The all-others sets add two
ablations of the corresponding method. A paired win requires beating
every applicable control on the very same query. Median wins need not
imply paired wins.

## What changed across query families?

Sums over 21 queries per row. Both candidates visit every site.
Percentages use 21 × 342,132 possible slots on each respective axis.

| Queries | Gate full estimates | Rivet full estimates | Rivet second slots | Rivet third slots | Ambiguous / exact evaluations per candidate |
|:--|--:|--:|--:|--:|--:|
| Held-out | 78,144 | 133,384 | 7.004% | 1.856% | 53 / 121 |
| In box | 245,907 | 605,568 | 33.075% | 8.428% | 114 / 237 |
| Exterior | 450,290 | 1,541,875 | 52.064% | 21.460% | 49 / 117 |

Sparse screening was less selective away from the measured surface.
Rivet made over 11 times as many complete estimates on the exterior
queries as on the held-out positions. These counters describe logical
work, not measured cache or DRAM traffic. Each candidate performed
216 ambiguous comparisons and 475 exact distance evaluations, including
final answers. A reduced estimate count alone did not predict latency.

## Scope and verification

One fixed run, no timing retries, one logical CPU (0) on a shared Intel
Xeon Platinum 8573C, AVX-512, GCC 14.2.0. All three input hashes matched
the [reviewed inspection](measured32-inspection.json). The corpus is a
single 3D reconstruction from real plant photographs, not raw LiDAR.
Source: Salter, Shrestha & Barbour (2020),
[Zenodo 4018242](https://doi.org/10.5281/zenodo.4018242),
[CC BY 4.0](https://creativecommons.org/licenses/by/4.0/).
Only the first family uses positions withheld from that reconstruction.

The synthetic parser and digest self-test passed. All **1,638 timed
answers** (63 queries × 26 methods) and 1,638 separate counter replays
matched the independent 18-limb integer oracle, including original-ID
tie order and all nine words of the exact squared distance. No query
matched a retained site. Each call followed a touch of a separate
128 MiB buffer; this is not a cold-cache guarantee. No persistent index
or state was reused across queries.

The single HTTPS acquisition took 25.112426 s. During this run the local
read took 38.621 ms, driver checksums 19.264 ms, PLY decode and finite
checks 8.204 ms, split and query construction 27.499 ms, and conversion
to columns 1.091 ms. None of these costs is inside the native-column
search timer. As in the inspection, these observations exclude process
startup, IPC and the C++ input and canonical-output hash checks.

To reproduce with the pinned local PLY and reviewed manifest from this
directory (see the protocol for the file identity and preconditions):

```sh
g++ -std=c++20 -march=native -ffp-contract=off -O3 -Wall -Wextra -Werror measured32.cpp -o measured32
taskset -c 0 ./measured32 --self-test
taskset -c 0 python3 -B measured32.py record "$PLY" recorded --pins measured32-inspection.json
```

The complete wall/CPU medians, aggregate work counts and paired-win
totals are in the linked tables. The source, queries, individual answers
and trial-by-trial rows are omitted. These results do not establish a
general speedup or any improvement in asymptotic work.
