# OQP cold solves and ordered vector updates

[Registered design](PLAN.md) · [Input inventory](files.csv)

Only the benchmark is Python. The solver under test is the C++ header
with SHA-256 `5c7f09ce1db3217215fb3eae6ac1126cf835eebef0f3b8cdec91ef30a43f1230`.
This runner rejects other headers and changes to the four adapters, input
manifest and original design. Use the v8 checkout for the commands below.
One CPU, one active child, four sequences, four solvers, two phases. The
predeclared group budgets total 3,400 seconds plus setup outside the groups.

## Reproduce

From the repository root, use Linux with Python 3.12, GCC 14 and
[the pinned packages](../requirements-bench.txt). Set an available logical
CPU. The synthetic run does not read the OQP data.

```sh
work=$(mktemp -d)
cpu=6
python3 -B qp/oqp/bench.py --cpu "$cpu" --synthetic --out "$work/toy"
python3 -B qp/oqp/check.py "$work/toy/evidence.jsonl"
```

For the measured streams, keep the archive and original arrays outside the
repository. No upstream program, script or build step is run.

```sh
rev=2a576ab7f5761918b66b726f55097855b73ee54b
curl -fsSL "https://codeload.github.com/coin-or/qpOASES/zip/$rev" -o "$work/oqp.zip"
python3 -B qp/oqp/extract.py "$work/oqp.zip" "$work/data"
python3 -B qp/oqp/bench.py --cpu "$cpu" --data "$work/data" --out "$work/run"
python3 -B qp/oqp/score.py "$work/run/evidence.jsonl" \
  --rows "$work/rows.csv" --groups "$work/groups.csv" > "$work/scores.json"
```

Each numerical file must match its registered Git blob ID. The harness
checks dimensions, constant row type and finite values, and uses the same
symmetric part of H for all solvers and reference checks. The loader rejects
`max |H−Hᵀ| / (1 + max |H|) > 1e-12`. The skew part contributes zero to
the quadratic form. It reports this discrepancy for each stream. It also
checks the supplied primal reference's normalized bound violation and
objective error against 1e-6. Neither stored optimizer nor objective
enters a solver call. See [the gates](../PUBLIC.md).

The benchmark checks partial-row retention, crash and memory exception
handling in synthetic mode. For an interrupted campaign, repeat the same
benchmark command with `--resume`. The directory is locked against concurrent
use. Identical metadata is required. Finished groups are retained; an
unfinished group is marked interrupted, **not** retried. Only groups never
started may run. The last incomplete write is discarded; previous complete
records still count. A group timeout is a budget miss, not a diagnosis.

## Re-score without numerical libraries

The scorer accepts a JSONL, gzipped JSONL or the shard manifest. Its
standard-library-only transport checks ordering and compressed, uncompressed
and whole-file SHA-256 values. Every compressed part is at most 180 KiB.
The natural unit is one solver/phase/sequence group. Large groups split by
repetition and then, only if needed, by contiguous row ranges.

```sh
python3 -B qp/oqp/shards.py pack "$work/run/evidence.jsonl" "$work/shards"
python3 -B qp/oqp/shards.py restore "$work/shards/manifest.csv" "$work/restored.jsonl"
cmp "$work/restored.jsonl" "$work/run/evidence.jsonl"
python3 -B qp/oqp/score.py "$work/shards/manifest.csv" \
  --rows "$work/all.csv" --groups "$work/compact.csv" > "$work/restored.json"
cmp "$work/restored.json" "$work/scores.json"
```

Rows in the raw logs are numbered from 1 within each sequence. For each
measured repetition `errors` lists primal feasibility, stationarity, signed
normal-cone projection, relative gap and relative objective error. The four
`us` fields are native total, setup, solve (including vector updates when
applicable) and binding elapsed time. These are **not** all additive.
`work` contains the same counters as [the public adapter](../PUBLIC.md).
Incomplete rows or any failed gate are not used for timing. Ordered row 1 is
only a startup, not an update. The detailed CSV includes preceding statuses
for each repetition. All ordered stream totals include row 1 and require
every row to pass. Timings may vary with host load and deadline effects.
