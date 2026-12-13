# QPLIB v13: one candidate-only repeat

This is a **repeat of the [same 14 cases](PLAN.md)**, not a second blind
holdout. No case selection, retuning, change of bounds or replacement of
failures. Compare one frozen candidate against the [v9 archive](v9.jsonl.gz)
including the three controls. Do not run v9 or a control again. Any timing
comparison is across different periods on a shared machine.

## Freeze

* Header SHA-256: `ecdb85573ad6dd3e81d548fe0de2360b5fd3be9420ab587e8d1c06388e9978c2`.
* The [adapter](candidate.py) narrows the original runner to xqp alone.
  It checks the v9 archive, tool and reference hashes before solving.
  Use the original bridge, cases, comparison and validation helpers at
  [a10291a](https://github.com/takanotaiga/x/tree/a10291a9ccfa7ffc8d67602f19b700441b067c26/qp).
  Their digests are pinned in [bench.py](bench.py). No route diagnostic.
* Keep all [28 byte hashes](inputs.csv), [reference audits](references.jsonl)
  and the original numeric order. Ten cases have KKT checks only. Three
  also use exactly feasible supplied upper bounds, and one a separately
  constructed feasible zero bound. Keep [the same interpretation](README.md)
  of the empty source file, signed dual, original decimal model and
  conditional optimal-value enclosures. No reference enters a solver.
* Pin CPU 6, one BLAS thread, same measured compiler, packages, flags,
  timers, solver tolerance 1e-7, verification gates 1e-6, and 2 GiB
  per-process address-space limit. Metadata differences outside the
  header, built bridge and follow-up provenance are rejected on real runs.

## Budget and stopping

Allow **at most 14 new groups**, each one discarded cold call and three
fresh measured calls. Per problem, allow 60 s for input loading and reference
checks, then 15 s for the group including warm-up and numerical checks.
This gives 840 s of loader caps and 210 s of solver group caps, plus
compilation, process overhead and separate exact audits. It is not an
end-to-end wall guarantee. Report the median native setup + first solve.
Do not include compilation, conversion, verification or binding overhead
in native time.

Stop after all 14 outcomes. Keep a load failure, timeout, crash, exception,
non-solved status or failed gate in the denominator without timing credit.
Use one output directory and the runner's exclusive lock. Do not start a
second campaign or retry a slow case. If interrupted, first confirm that
the prior process group has exited. Use the **same command and directory**
with `--resume` only when the original `metadata.json` exists. Changed
metadata is rejected. Finalized cases and complete journal records are
kept, an unfinished group is scored as interrupted, and only still-unopened
cases run. An interrupted run without valid metadata needs review.

Report passes over 14 first, KKT-only and both kinds of upper checks,
exact primal feasibility and value enclosures separately. For v9 and each
control, report mutual passes, both one-sided counts, neither, v13 wins
and median reference/v13 on mutually timed passes. No combined solver,
best-of-revisions score or imputed runtime.

## Reproduce on the frozen host

From the repo root with the [same environment and input verification](README.md#reproduce),
set `header` to the frozen v13 header and `work` to a fresh directory
containing only verified `data/`. Stage the archived adapter sources:

```sh
rev=a10291a9ccfa7ffc8d67602f19b700441b067c26
mkdir "$work/helpers"
for f in bridge.cpp cases.py compare.py public.py; do
    git show "$rev:qp/$f" > "$work/helpers/$f" || exit 1
done
digest=ecdb85573ad6dd3e81d548fe0de2360b5fd3be9420ab587e8d1c06388e9978c2
v13() {
    python3 -B qp/fresh/candidate.py run --cpu 6 --header "$header" \
        --qp-dir "$work/helpers" --sha256 "$digest" "$@"
}
v13 --synthetic --out "$work/test"
python3 -B qp/fresh/candidate.py score "$work/test/evidence.jsonl"
```

Run the actual repeat once, separately from the three toy groups:

```sh
v13 --data "$work/data" --out "$work/run"
python3 -B qp/fresh/candidate.py score "$work/run/evidence.jsonl" \
    --rows "$work/v13.csv" > "$work/comparison.json"
```

Re-scoring reads only evidence and benchmark metadata. It does not call
a solver. The candidate CSV contains 14 rows; reference rows remain in
the original [v9 evidence](v9.csv).
