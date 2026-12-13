# OQP v14: one repeat of both phases

Repeat **all four cold and all four ordered groups**, once each for
xqp v14. This is the [same population and protocol](PLAN.md) used for
[v8 and its controls](RESULTS-v8.md), not another independent holdout.
Keep every case, reference and non-passing outcome. Do not run an older
solver or external control again. No selection by stream, row or revision.

## Frozen scope and stop rule

* Candidate header SHA-256:
  `8ba5c068eaa84e08b670de7f6f434283d9520415afb9ba14b161b35fd0c8f3bd`.
  The [candidate adapter](candidate.py) restricts [bench.py](bench.py)
  to xqp. Keep the [original input hashes](files.csv), helpers, compiler
  and timer boundaries. No diagnostic bridge, initial reference point
  or reference objective may enter the solve.
* One logical CPU (6), one active worker at a time, single-threaded BLAS,
  2 GiB per-process address space. Run cold then ordered, each in the
  original order: chain80, chain80w, crane and diesel. The wall budgets
  per phase are 60, 60, 185 and 120 seconds, **850 s total** across eight
  groups, plus compilation and preprocessing. Each cap includes the
  discarded full pass, three measured full passes, checks and worker
  overhead. The 1,723 cold positions require a fresh setup and first
  solve each; the ordered phase has four distinct startups and 1,719
  updates. No reset after a non-solved status unless forced by the API.
* Stop after those eight groups. Timeouts, crashes, input failures and
  exceptions retain their original status and completed records. Keep
  all requested rows in the denominator. Only three solved trials with
  all five errors ≤1e-6 at tolerance 1e-7 qualify. Do not substitute a
  shorter sequence, retry a started group or impute a failed row's time.
* Use one locked output directory. If interrupted, confirm the old
  process group has exited. Only with existing `metadata.json`, repeat the
  original command with `--resume` and unchanged arguments. Metadata
  must match, finished group journals are hash-checked, and an unfinished
  group is recorded as interrupted. Retain complete trial lines; discard
  only a torn final write. Only previously unopened groups can start.

## Scoring and comparison

Report cold, startup and update coverage separately, including per-stream
counts, the unweighted mean of the four coverage fractions and the row
totals. Compare native setup plus first solve, or update plus solve, using
the median of three trial totals. As in v8, exclude input conversion,
bindings and scoring from the native timer.

Match each candidate row to the same row in the [v8 evidence](evidence-v8/manifest.csv)
for xqp v8, OSQP, PIQP and ProxQP. These archived runs were measured
**at a different time** on a shared host. Report mutual, one-sided and
neither-pass counts; compute reference/v14 ratios and wins on mutually
verified timed positions only. Compute cold/update analogously on
positions 2 onward. A four-sequence timing ratio is the geometric mean
of sequence medians, undefined if **any** stream lacks a timed pair.
Whole ordered-stream totals include startup and require every row to pass.

## Reproduce on the frozen host

Use the [original environment and external data extraction](README.md#reproduce)
and set `header` to the pinned v14 header. The unchanged native adapter
and checks are from [a10291a](https://github.com/takanotaiga/x/tree/a10291a9ccfa7ffc8d67602f19b700441b067c26/qp).
From the repository root, with a fresh `work` directory containing
`data/`:

```sh
rev=a10291a9ccfa7ffc8d67602f19b700441b067c26
mkdir "$work/helpers"
for f in bridge.cpp cases.py compare.py public.py; do
    git show "$rev:qp/$f" > "$work/helpers/$f" || exit 1
done
v14() {
    python3 -B qp/oqp/candidate.py run --cpu 6 --header "$header" \
        --qp-dir "$work/helpers" "$@"
}
v14 --synthetic --out "$work/test"
python3 -B qp/oqp/candidate.py score "$work/test/evidence.jsonl"
```

After verifying the synthetic groups, run the measured repeat once:

```sh
v14 --data "$work/data" --out "$work/run"
python3 -B qp/oqp/candidate.py pack "$work/run/evidence.jsonl" "$work/shards"
python3 -B qp/oqp/candidate.py score "$work/shards/manifest.csv" \
    --rows "$work/rows.csv" --groups "$work/groups.csv" > "$work/comparison.json"
```

The CSVs contain only v14. The JSON includes separate archived comparison
columns; `xqp` denotes v14 and `xqp_v8` the earlier candidate. Offline
rescoring validates the journal and shard order without invoking solvers.
