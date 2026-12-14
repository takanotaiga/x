# Cold start repair for difference constraints

The [previous experiment](../quotient/README.md) failed to find a strict
interior point on 16 feasible chains. This separate wrapper recovered
**16/16** and verified **36/36 new chain and tree cases**. It leaves
Quotient, Network and stock unchanged. The repair still runs the original
failed search first, and 43 of those 52 retries used the normalized stock
solver. **No speed claim.**

The first design required exactly zero incoming multipliers on every
artificial box. It **failed**: just 9/52 cleared that test. A separate
[dual-transfer step](DUAL.md), specified after development and before
drawing fresh inputs, accounts for the other 43 successes. It does not
modify the primal point.

[Original plan](PLAN.md) · [Header](graph.hpp) · [Generator](samples.py)
· [Counts and worst residuals](result.json)

## Cold problems passing every original-unit gate

| Family | Inputs | Quotient | New graph witnesses | Raw zero gate | With transfer |
|---|---:|---:|---:|---:|---:|
| Archived primary and stress | 96 | 78 | 0 | 78 | 78 |
| Archived disjoint pairs | 16 | 16 | 0 | 16 | 16 |
| Archived long chains | 16 | 0 | 16 | 7 | 16 |
| New long chains | 12 | 0 | 12 | 0 | 12 |
| New branching trees | 12 | 0 | 12 | 0 | 12 |
| New trees with dependent equalities | 12 | 0 | 12 | 2 | 12 |
| New mixed sparse controls | 12 | 6 | 0 | 6 | 6 |
| New forced boundary | 12 | 0 | 0 | 0 | 0 |

All 100 previously successful calls stayed on their original path.
The transfer variant returned 152 points across 188 problems, all
independently verified. It passed each 11/12 new graph coverage gate
and the 15/16 archived chain gate. The raw variant missed all four.
These are synthetic problems with one fresh seed, not a public QP suite.

Each fresh family contains six N=32 and six N=64 problems. The new
graphs use permuted coordinates, heterogeneous power-of-two variable
and row scales, narrow difference corridors, and shuffled edges. Linked
trees also include explicit equality triangles and opposite duplicates.
Generation checks feasibility in exact arithmetic but does not supply
the profile or an optimizer to the solver.

**Limits.** The mixed family includes six ordinary successes and six
difficult starts with a three-term row; the latter are deliberately
outside the graph route. In 12 forced-boundary cases, two inequalities
touch and leave no strict point. The wrapper refused all of them,
without declaring infeasibility. A smoke example also demonstrates a
nonempty open interval too narrow for the grid. The archived hidden
equalities and two extreme-scale refusals are not repaired.

## How the retry works

1. Run [Quotient](../quotient/quotient.hpp) normally. Only a Phase-I
   exhaustion can trigger a retry. Reuse its verified scaling T. Require
   each row in scaled coordinates to be a one-coordinate bound or a
   signed difference, with exact common power-of-two coefficient magnitude.
   Normalize it, checking exponent round trips. Require endpoints within
   ±16, explicit equalities on the lattice, and room for N extra rows.
2. Add an origin vertex for coordinate bounds. On the 2⁻⁴⁰ lattice,
   strict l < zᵢ − zⱼ < u becomes the integer interval from
   floor(2⁴⁰ l)+1 to ceil(2⁴⁰ u)−1. Keep explicit equalities fixed.
   Try reserving an extra 1/32, then 1/128 of each integer width per
   side (rounded down), then only the strict lattice bounds.
3. Use two directed inequalities per interval and synchronous shortest
   path relaxation from all-zero distances. At most N+1 rounds are
   allowed per attempt. Integer path lengths are bounded by 97 arcs of
   magnitude below 2⁴⁵. Subtract the origin distance, lift the grid
   witness and check **every** original row. A failed tightened graph
   is not a proof about the original feasible set.
4. Quotient starts at leading box midpoints. Prepend strictly redundant
   identity boxes centered at the graph witness, retaining the entire
   original QP. Their radii are 64 times the coordinate scales. Verify
   containment and midpoint equality before solving, and require exactly
   the same witness after lifting. These synthetic boxes must be slack.
5. Tiny residual duals on artificial boxes failed the original zero test.
   For the second route, refuse incoming magnitudes over 1e−12. Add each
   multiplier to the identical original box normal and set the artificial
   multiplier to zero. The largest measured incoming magnitude was below
   2.45e−18. Stationarity is preserved algebraically, **not** necessarily
   complementarity or objective bounds. Recheck all five tests from
   scratch on the original problem, without the artificial boxes.

The [independent rational audit](../quotient/audit.py) verifies the
scaled curvature bound, every claimed witness, and the actual primal
violation, projected normal, normalized complementarity, scaled
stationarity and objective-interval width at 1e−6. Only the objective
upper witness can use projection or retraction; the returned primal
is unchanged. The largest interval width on the 52 repaired inputs
was below 1.27e−12. These are tolerance checks, not assertions that
the returned binary64 points are exactly feasible.

## Work accounting

The 52 recovered cases first spent **6,656** cyclic sweeps (128 each).
They then used 52 graph attempts, 539 synchronous relaxation rounds,
95,116 directed arc tests, 52 new cyclic sweeps and 52 full retries.
All 52 witnesses used the first margin. The 12 boundary cases alone
spent 36 unsuccessful graph attempts and 379,080 arc tests. Across all
188 calls the original solver invoked normalized stock 27 times and the
retries 43 more times. The aggregate includes failures. These counters
describe extra work, not an end-to-end cost estimate.

## Reproduce

Linux x86-64, GCC 14.2, Python 3.12, NumPy 2.3.5. One fresh seed was
drawn after freezing code and both plans. The source hashes also link
the archived tests. Run here; no third-party solver is required.

```sh
set -eu
(cd ../quotient && sha256sum -c frozen.sha256 && sha256sum -c starts.sha256)
sha256sum -c frozen.sha256
python3 -B graph_score.py result.json
work=$(mktemp -d)
sh build.sh "$work/build"
c++ -std=c++20 -O0 -ffp-contract=off -fsanitize=address,undefined \
    -fno-sanitize-recover=all -fno-pie -no-pie -fno-omit-frame-pointer \
    smoke.cpp -o "$work/build/smoke-san"
ASAN_OPTIONS=detect_leaks=0 "$work/build/smoke-san"
export OMP_NUM_THREADS=1 OPENBLAS_NUM_THREADS=1 MKL_NUM_THREADS=1
python3 -B bench.py "$work/build/compare.so" --seed 0x47108a41665fdea4 \
    --output "$work/run"
python3 -B graph_score.py "$work/run/result.json" "$work/run/calls.jsonl"
```

The scorer checks the committed aggregate and reports both sets of
gates. Given local per-call logs it also rebuilds the aggregate.
No original logs or binaries are included.
