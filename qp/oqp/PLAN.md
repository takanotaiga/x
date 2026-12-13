# Online QP: four fixed sequences, cold and ordered updates

**Design only.** The protocol and solver header SHA-256 must be recorded
before opening any matrix or running any solver on these problems. The
inventory reads only names, dimensions, documentation, and counts/precision
of reference objectives. Do not choose parameters or a revision from results.

## Population

Use all four sequences, in the order below, at the
[pinned COIN-OR OQP directory](https://github.com/coin-or/qpOASES/tree/2a576ab7f5761918b66b726f55097855b73ee54b/testing/cpp/data/oqp).
The [manifest](files.csv) gives upstream Git blob IDs and lengths for the
numeric files (Git SHA-1 includes the blob type, length and zero delimiter).
Read data only, not upstream solver or loader code. The repository includes
[LGPL 2.1](https://github.com/coin-or/qpOASES/blob/2a576ab7f5761918b66b726f55097855b73ee54b/LICENSE).
The sequence notes credit the Online QP Benchmark Collection maintained
by Moritz Diehl and Hans Joachim Ferreau. They do not specify separate
data redistribution terms. Keep all source arrays and references external.

| Sequence | Rows | Variables | Linear rows excluding bounds | Updates |
| --- | ---: | ---: | ---: | ---: |
| chain80 | 101 | 240 | 0 | 100 |
| chain80w | 101 | 240 | 709 | 100 |
| crane | 921 | 57 | 160 | 920 |
| diesel | 600 | 20 | 20 | 599 |
| Total | 1,723 | | | 1,719 |

Each is a **time-ordered stream**, not independent random samples. Two
streams model similar spring chains. Preserve every original row, including
repeats. Do not reorder by difficulty, thin the stream or pool results with
Maros–Mészáros. This tests state reuse, not large sparse scaling.

## Inputs and gates

Use binary64 throughout. Validate dimensions, counts, finiteness and the
four manifest-specific hashes per sequence for dimensions and the three
references, plus all numeric input hashes. Keep one fixed H and, where
present, A per sequence. Map each row to
`min 0.5 xᵀ H x + gᵀx`, with interval constraints in the order
`[I; A]` using `[lb; lbA]` and `[ub; ubA]`. No explicit equalities are
declared. Retain bound rows throughout each sequence. Recognize absent
endpoints beyond ±9e19 as in [the public benchmark](../PUBLIC.md);
[upstream's nominal infinity](https://github.com/coin-or/qpOASES/blob/2a576ab7f5761918b66b726f55097855b73ee54b/include/qpOASES/Constants.hpp)
is 1e20. Check symmetry; reject inconsistent dimensions, an unsupported
changing row type or invalid input rather than modifying it for one solver.

All 1,723 rows have one finite published `obj_opt` each. Printed precision
is not a guarantee. Check the supplied primal reference against the stored
objective and feasibility, and disclose disagreements. Do not use `x_opt`,
`y_opt` or `obj_opt` for initialization, settings or stopping. Compare every
measured solution against the original row and published objective using
the same five gates as [the larger split](../holdout/SCORING.md): solved
status, finite primal feasibility, stationarity, normal-cone, gap and
objective errors each ≤1e-6 on **all three trials**, at 1e-7 solver
tolerances. Reference disagreements and every failure stay in the denominator.

## Runs and budget

Use the pinned xqp revision, OSQP direct 1.1.3, PIQP sparse 0.8.1 and
ProxQP sparse 0.8.4, the same settings and native timer boundaries as
[the public adapters](../compare.py). Retain their default paths, including
bound handling on an identity constraint matrix. Use one pinned CPU, one
BLAS thread, one solver process at a time, and the public compiler flags.
Record CPU, host, package versions, source hashes and compiler. Rotate the
four solver groups by sequence index within each phase.

* **Cold**: one fresh solver construction and first solve for every row,
  reporting setup, solve and their sum. No model or factorization reuse.
* **Ordered**: build a fresh solver at row 1, report its setup and first
  solve separately, then update the changing vectors and solve all later
  rows without a reset, including after a non-solved status if the API
  permits. Score update + solve together (xqp receives vectors at solve).
  Do not count row 1 as an update. A failed preceding status is not a
  reason to drop the next query; record it so the state history is clear.
  Report the whole-stream total separately, including the first row.
* For each phase and solver-sequence group, make one discarded full pass
  followed by three measured full passes; rebuild all state before each
  pass. Discard only warm-up measurements, not the initial problem from a
  cold pass. Never mix cold and ordered rows into one timing distribution.
  Exclude parsing, conversion, binding overhead and verification from the
  native timer; preserve binding times as a separate cross-check.

Allow a 2 GiB process address-space cap and a wall limit of
`max(60, ceil(rows / 5))` seconds for the entire four-pass group, including
worker overhead and verification. The 32 groups thus have a combined cap
of 3,400 seconds plus untimed preprocessing. On timeout, crash or exception,
retain the group status and all completed records. Only rows with all three
measured records can pass; incomplete rows are failures with no timing credit.
Never substitute a faster repeat for a timeout or silently retry.

## Score before comparing speed

For **each** phase, give validated rows / all eligible rows per sequence,
the unweighted mean of the four pass fractions (primary) and pooled
passes / 1,723 cold or / 1,719 ordered updates (secondary). For each pair
report mutual, candidate-only, reference-only and neither-pass counts.
Use only rows verified by both with positive finite native timers.
Compare their per-row medians of three total native times, not sums of
component medians. Report wins and median reference / xqp ratio within
each sequence. The macro timing summary is the geometric mean of the four
sequence medians. If any sequence has no eligible pair, leave this macro
ratio undefined. Also give per-solver within-row cold / update ratios on
common verified rows 2 onward. Report full-stream timing ratios only where
all rows, including row 1, verified for both. Ratios above one favor the
denominator. All timings are descriptive of this fixed CPU and workload.
