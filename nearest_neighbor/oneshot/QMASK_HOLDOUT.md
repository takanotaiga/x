# QMask: independent Q=16 holdout on wider and correlated inputs

**Passed all 8 primary groups.** The 56 primary batches all beat the
41 controls individually. Group median ratios were 1.602–2.143× versus
the strongest control, which was always the same-validation AVX-512
`tile4` scan. The two adverse tests for tied or late-arriving sites
still lost **all 14 batches**, by large margins. All 56,448 returned
(ID, squared distance) pairs across all methods and cases matched the
independent 128-bit exhaustive oracle.

The [prespecified gate](QMASK_HOLDOUT_GATE.md) required **both** a
1.25× median ratio and at least 5/7 strict paired wins in **each** of
eight primary groups. A paired win means beating every one of the 41
alternatives on the same trial, not just beating the control with the
best overall median. Here a ratio is the fastest control median divided
by the QMask median, so above one favors QMask. All times below are wall
latencies for **the complete 16-query batch**, with validation and any
construction included.

| Law | N=393,251 | N=1,310,751 |
|---|---:|---:|
| Full-width uniform | 438 µs / 1.958× | 1,276 µs / 2.143× |
| Full-width quartic skew | 385 µs / 2.129× | 1,675 µs / 1.602× |
| Cluster mixture | 521 µs / 1.629× | 1,472 µs / 1.768× |
| Thin sheet, local query patch | 459 µs / 1.772× | 1,391 µs / 1.910× |

Cells show QMask median latency and the ratio versus `tile4`. The
**individual** paired ratios against the fastest same-trial alternative
ranged from 1.062× to 2.622×; 7 of 56 were below 1.25×. The 1.25×
criterion applies to **group medians**, not each batch.

### Adverse groups, N=393,251

| Law | QMask median | Fastest control | Ratio | Paired wins |
|---|---:|---|---:|---:|
| Cluster sites, uniform queries | 500 µs | tile1 | 2.213× | 7/7 |
| Queries above the sheet | 602 µs | tile1 | 2.025× | 7/7 |
| All equal distances | 11,325 µs | AVX-512 raw512 | 0.210× | 0/7 |
| Distant prefix, useful suffix | 10,831 µs | AVX-512 raw1024 | 0.219× | 0/7 |

The last two cases intentionally make every query/site pair pass the
frozen tables. QMask then pays for table filtering **and** scalar
refinement of the whole input. The direct SIMD distance scans win
despite checking the input again for each query.

The [previous test](QMASK_RESULT.md) scored different laws, smaller
widths, five trials and a median-only threshold. This holdout uses other
seeds and sizes, targets the full signed-30-bit range, and adds a
thin sheet with a localized cluster of 16 queries. The solver, method
definitions and checked input contract did not change. The machine did
not change either. The two campaigns are not pooled. Neither a pass nor
a loss here implies anything about a single query, different processors
or asymptotic superiority.

## Per-trial evidence

* [All primary and hostile wall and thread CPU ratios](qmask-holdout-results/summary.md)
* [Per-control medians, including index construction](qmask-holdout-results/medians.csv)
* [Per-family winners, ratios and joint wins](qmask-holdout-results/groups.csv)
* [Individual calls, all answer pairs, oracle, preflight metadata and hashes](qmask-holdout-results/)

Each `g*.csv` file represents one group and all 294 calls in their
actual shuffled order. Registry names distinguish methods with the same
kernel name but different vector widths. For a non-indexed method,
`build_ns=0` records no **separate** site-index construction interval;
all transient work including building QMask tables remains charged in
the total. Per-method wins in `medians.csv` are candidate wins against
that method; family wins in `groups.csv` require beating the entire family.

## Verify without running a benchmark

From `nearest_neighbor/oneshot/` in the frozen checkout:

```sh
sha256sum -c qmask-freeze.sha256
sha256sum -c qmask-campaign.sha256
sha256sum -c qmask-holdout.sha256
python3 -B qmask_holdout.py qmask-holdout-results
```

The offline verifier checks the metadata and evidence hashes, original
method bodies, independently reconstructed method orders and generator
prefixes, every logged (ID, squared distance) against the retained
exhaustive oracle, and all reconstructed tables. It does not run any
timed methods. Independent reproduction uses a fresh directory as
described in the [protocol](QMASK_HOLDOUT_GATE.md). No warmups, reruns,
omitted methods, post-hoc distribution choices or removed observations.
