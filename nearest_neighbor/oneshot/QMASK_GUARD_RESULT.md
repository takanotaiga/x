# QMask guard: single charged-failover campaign

**The guard failed its prespecified gate.** Six of eight primary and both
required dense groups passed. Against original QMask, the guard cut the
two dense-case median latencies by factors of 7.324 and 9.106, but added
38.3% and 44.1% on two ordinary groups. The one bounded campaign took
108 seconds. All 59,136 (ID, squared distance) pairs from 3,696 timed
calls matched the independent exhaustive oracle. No default changed.

This is an exact **known-16 batch** from ordinary raw signed-30-bit XYZ
sites on one Xeon Platinum 8573C logical CPU. All 16 queries were
available at entry. Construction, admission, all temporary tables and
the handoff are included. The unmodified [QMask](QMASK.md) and all
earlier results remain unchanged. This is not a single-query latency
or a general speed guarantee.

## How to read the result

The [frozen gate](QMASK_GUARD_GATE.md) deliberately scores two different
questions. First, can the guard preserve the original primary advantage
with at most 10% median overhead? Second, can it fix the two required
dense regressions? The strongest **other 42** includes the standalone
dense-safe scan and 41 earlier baselines. **All 43** also includes
QMask itself. No control is omitted from the published timing tables.
Ratios are comparator median divided by failover median; above one
favors failover. The decision uses exact integer wall nanoseconds.

### Required groups

* **Uniform, N=327,683:** guard 417,433 ns vs QMask 301,840 ns.
  The ratio against the strongest other42 comparator was 1.590×
  (tile4), but 38.3% overhead vs QMask exceeds the 10% cap.
* **Quartic skew, N=1,048,591:** guard 1,637,249 ns vs QMask
  1,136,248 ns, or 44.1% overhead. The best other42 median was
  2,045,514 ns (dense-safe), giving 1.249360×. This also fails the
  1.25× threshold. Integer comparison: 4 × 2,045,514 = 8,182,056
  is less than 5 × 1,637,249 = 8,186,245.
* The six remaining primary groups met all three tests. Across
  all eight primary groups the guard beat every one of the other42
  in 55/56 paired trials but beat **all 43** in only 31/56.

The untimed work audit saw no transfer in all 56 primary batches:
maximum debt 52 versus a threshold of 1,024, same number of full
distances as QMask. The guard still performs extra mask counting,
debt and handoff checks. These records alone cannot isolate the
cause of the two observed median regressions.

At N=327,683 both required dense groups switched at global ID 608, after
96 map-screened sites. While the guard beats QMask on both, standalone
dense-safe was faster in both measured medians.

| Case | QMask ns | Guard ns | Dense-safe ns | QMask / guard | Wins vs all 43 |
|---|---:|---:|---:|---:|---:|
| Ties | 13,062,506 | 1,783,417 | 1,763,623 | 7.324× | 2/7 |
| Distant prefix | 8,900,494 | 977,454 | 920,045 | 9.106× | 3/7 |

### Additional stress diagnostics

For the 80-site dense burst, the guard permanently switched at 8,288,
although useful filtering resumed shortly afterward. Its 611,239 ns
median vs QMask's 362,190 ns was a loss, and it won 0/7 paired trials
against all controls. For a dense suffix starting at 65,536, the guard
switched at 65,632 and reached 1,416,631 ns vs QMask's 7,339,086 ns
(5.181×), winning 6/7 trials against all controls. Neither diagnostic
can rescue a failed primary gate.

### Evidence and labels

* [Wall and thread CPU tables with paired wins](qmask-guard-results/summary.md)
* [Exact gate inputs and pass/fail conditions](qmask-guard-results/decisions.csv)
* [Per-method medians and individual control ratios](qmask-guard-results/medians.csv)
* [Family winners and strict paired wins](qmask-guard-results/groups.csv)
* [Separate untimed work audit](qmask-guard-results/work.csv)
* [Raw calls, oracle pairs, bounds and identity hashes](qmask-guard-results/)

The old raw-log label `candidate,bitmap` identifies **original QMask**,
retained so its method body is byte-identical to the earlier runner.
The tested failover is `guard,failover`; the independent fallback
control is `standalone,dense-safe`. Negative offsets in the work audit
mean no trigger or no actual transfer. A zero build split means no
separately timed site index; it does not exclude solver initialization
from the total. The per-method wins and ties belong to the guard.

## Offline verification

From `nearest_neighbor/oneshot/`:

```sh
sha256sum -c qmask-freeze.sha256
sha256sum -c qmask-campaign.sha256
sha256sum -c qmask-holdout.sha256
sha256sum -c qmask-guard.sha256
sha256sum -c qmask-guard-run.sha256
python3 -B qmask_guard_once.py qmask-guard-results
```

The script never times a method. It reconstructs the shuffle and
fixture prefixes, checks work bounds and method identity, compares all
returned (ID, squared distance) pairs with the logged 128-bit oracle,
and recomputes every table and threshold. Each `g*.csv` contains all
308 measured calls in that group's original shuffled order.

To independently reproduce on a matching host, use a **fresh** output
directory; do not pool replications with the frozen run:

```sh
sh qmask_guard_once.sh prepare independent-guard
sh qmask_guard_once.sh run independent-guard
python3 -B qmask_guard_once.py independent-guard
```

Preparation runs an untimed preflight in a separate process. It checks
bounds on all synthetic data, compares the new paths and original bitmap
to the exhaustive oracle and records work. No trace, winner, table or
stored site index is provided to a measured solver. The run command
verifies the frozen sources and executable before launching the bounded
one-shot process. No repeated timing, outlier removal, method pruning,
trial selection or retuning.
