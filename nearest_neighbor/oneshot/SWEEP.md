# Optional AVX-512 scheduling experiment

This experiment measures the [one-pass solver](README.md) on a **single**
AVX-512F+VL host. It is not runtime dispatch. Do not pool runs from
different CPUs, infer an AVX-512 win from an AVX2-only run, or select
a different fastest variant for each test case.

## Before looking at hold-out data

The unchanged production `window` uses four folded blocks and 256 sites
of T0 lookahead. With `-DXNN_SCAN_SWEEP` the raw-only harness additionally
times seven fixed experimental schedules:

| family | (blocks per group, sites prefetched ahead) |
|:--|:--|
| masked comparisons | (3,512), (4,512), (4,1024) |
| unsigned vector minima | (3,512), (4,256), (4,512), (4,1024) |

For a folded lane, any in-range test passes iff the minimum unsigned
coordinate offset across blocks is ≤ 2R. The second implementation computes
that minimum in full vectors before producing a mask. The first intersects
out-of-range predicates directly in mask registers, then complements.
Both can over-admit cross-site coordinate combinations and therefore
re-evaluate all corresponding sites with full exact distances and ID
ties. Three-block variants group 48 sites instead of 64. The initial
32-site seed and all validation costs remain inside each timed call.

Competing direct scans are the scalar partial-distance method and the
full-distance SIMD kernel with **no prefetch**, or 256, 512 or 1024 sites
prefetched ahead. This gives each memory lookahead a matched control.
There are 13 methods including production. The same 128 MiB conditioning,
per-round shuffled order, independent warm queries and exhaustive oracle
checks apply to every method. No result is reported as a sublinear scan.

1. Development seed 7907; N=262,144 and 1,000,003; uniform, clustered
   and quartic skew. Each law and N uses eleven rounds. Compare the best
   median raw time to each candidate's median wall time to first result.
2. Lock **one** candidate maximizing the minimum of these six ratios.
   The geometric mean breaks ties; remaining ties keep declaration order.
   Production is eligible. Write `locked.txt` before any new seed.
3. Evaluate the same candidate on previously unused seeds 684137,
   953143 and 731159. Record every candidate and every trial; the summary
   only scores the locked candidate and unmodified production against
   the strongest raw control. Report the median across seed ratios,
   the range, and the number of individual paired wins against every
   raw control. For CPU and warm columns the fastest control is chosen
   afresh using that metric.

## Run or replay

Use a Linux runner with AVX-512F and VL, GCC, and Python 3.8 or later.
Run **all stages on the same host**, from `nearest_neighbor/oneshot/`:

```sh
flags="-std=c++20 -O3 -march=native -I.. -DXNN_SCAN_SWEEP"
g++ $flags check.cpp -o sweep-check
./sweep-check
g++ $flags bench.cpp -o sweep
python3 sweep.py sweep-results --exe ./sweep
python3 sweep.py sweep-results --replay
```

Optionally prefix the first Python invocation with `taskset -c N` for an
available core; subprocesses inherit the affinity. The destination must
be empty or absent. Keep the whole output directory together, including
the CPU model, lock file, eight trial CSV files and `summary.md`.
`--replay` verifies that the development choice matches the lock, all
methods are present and the result IDs and distances match, then recomputes
the summary without benchmarking. The ordinary build without the macro
does not run the schedule sweep.
