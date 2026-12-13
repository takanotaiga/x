# Frozen design for the larger Maros–Mészáros split

No outcomes from this split enter solver selection. Use the 96 problems with
nominal N > 256. Tier upper bounds are 1,000, 5,000, 20,000 and 100,000.
The smoke cases are the minimum SHA-256 of "xqp-mm-holdout-v1/" + exact
archive stem in each tier. The operational go/no-go is whether loading,
isolation, accounting and resource budgets work, not which solver wins.
The remaining 92 are disjoint. Include the smoke once in the full score.

Give each solver-case group a single process, a discarded first cold run and
three measured cold runs. Caps are 2, 4, 6 and 10 seconds for the whole
group, respectively, with a 2 GiB process address-space cap. Rotate solver
order by problem. Do not count decoding, fork, validation, sparse format
conversion or compiler time as native setup or solve. Use the same numerical
checks and configuration as ../PUBLIC.md, including every status and
timeout. A partial group is not a pass; never impute a time for a failed
or missing group.

Report (1) valid coverage over all 96 and by tier, (2) joint passes and
one-sided passes for each solver pair, (3) reference / xqp median native
times on mutual passes only, and (4) matched-family growth, actual sparse
KKT input nonzeros and an all-row skyline storage proxy. Also report diagonal
vs coupled Hessians, excluding the repeated LISWET family as a sensitivity
check, and above/below the original 24 Mi-double skyline cap. These are
descriptive strata, not gates or reasons to discard cases.

Preselected growth contrasts: M to L for CVXQP1, CVXQP2 and CVXQP3; 7 to 22
for QGROW; 1 to 3 for QSCFXM and QSCTAP; 04 to 12 separately for QSHIP S
and L; 050 to 200 and 101 to 201 for CONT. Growth uses native medians of
the endpoints only if both pass. Problem structure may change even within
a family. Neither a tier comparison nor a pair of endpoints establishes an
asymptotic complexity bound.

## Reproduce

From the repository root with Linux, Python 3.12, GCC 14, dependencies in
`qp/requirements-bench.txt`, and the archive/table pinned by
[the public protocol](../PUBLIC.md). Use the v5 snapshot and verify its
digest below. A newer solver is a different experiment.

```sh
archive=mm.zip
objectives=00README.QP
python3 -B qp/holdout/plan.py --archive "$archive" --objectives "$objectives" > inventory.csv
cmp inventory.csv qp/holdout/inventory.csv
digest=3c7444b4cbc72f764dc9e9ebd420d14d7c97245a6a1340320e80c9bea29ba832
for stage in synthetic smoke rest; do
    python3 -B qp/holdout/run.py --cpu 6 --header qp/qp.hpp --sha256 "$digest" \
        --archive "$archive" --objectives "$objectives" --stage "$stage" \
        --output "$stage.csv" --raw "$stage.jsonl" || exit 1
done
```

Select an available CPU in place of 6. Output paths must be unused.
The synthetic test uses no public matrix, probes timeout/exception/crash
handling and checks a small known optimum through all four solvers.
The input archive stays external. `plan.py` uses only the ZIP directory and
the metadata columns; it does not open a matrix or parse optimal values.

The two public stages must use identical inputs, solver, runner and settings.
The runner pins one CPU, sets BLAS and OpenMP to one thread, compiles its
bridge against a temporary copy of the frozen standalone header, decodes one
case at a time, and forks one child for each complete solver group.
The address-space limit applies separately to parent and child after
imports/build. The wall deadline includes worker overhead and validation.
It is a safety bound, **not** a native timer. A timeout, memory exception,
abnormal process exit, loader error or profile limit remains in the output.
A signal is reported as a signal, not diagnosed as out-of-memory.

For comparability with the development table, use absolute and relative
solver tolerances of 1e-7. Require solved status and all five original-space
errors at most 1e-6 on every measured repeat. Median native time is the
median of each setup + solve, not the sum of two medians. The discarded
initial call is only a warm-up. ProxQP's native timer excludes allocating the
empty object. The JSONL records unrounded errors, settings and trial times;
the CSV is a per-group convenience summary. One pinned virtual CPU does not
eliminate host load or timing noise.

`kkt_lower_nnz` counts strict lower P, the retained A rows and one diagonal
per KKT variable. `skyline_doubles` counts symbolic lower-profile slots,
inserting multipliers after their last primal in stable row order. It is
not measured fill: working-set and reduced interior systems can differ.
Original table M and NZ need not equal the converted matrix dimensions or
nonzeros. QNZ = 0 means diagonal Hessian, **not** uncoupled constraints.
