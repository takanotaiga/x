# QMask: the known-16 microbatch, one synthetic timing campaign

**Passed the preregistered Q=16 gate on this host.** Across the six
primary size/law groups, every median was 1.398–2.261× faster than
the fastest median of the 41 alternatives. That comparator was always
the checked, site-tiled AVX-512 `tile4`, not an index that had to be built.
QMask won 28/30 paired primary batches against all competitors at once.
All 30,240 returned query answers matched the independent exhaustive oracle.
**Large losses remain** on ties and adversarial order.

This is a separate operation on the ordinary, arbitrary-order signed
30-bit XYZ vector with **all 16 queries already available**. The measured
quantity is the time from raw sites plus those queries to the complete
16-answer batch, including admission and all setup. Not a time to the
first answer of a sequence; do not divide it by sixteen to predict that
latency. No site index is reused across calls. No new default.

* [Algorithm, proof and untimed losses](QMASK.md)
* [Frozen hypotheses and threshold](QMASK_GATE.md)
* [Wall and CPU tables by group](qmask-results/summary.md)
* [Best medians, ratios and paired wins by family](qmask-results/groups.csv)
* [All 42 methods, build and post-build medians, paired results](qmask-results/medians.csv)
* [Raw calls, per-query IDs and distances, independent oracle, hashes](qmask-results/)

## Scope and interpretation

| Sites | Uniform | Clustered | Quartic skew |
|--:|--:|--:|--:|
| 262,144 | 304 µs / 1.854× | 303 µs / 1.761× | 268 µs / 2.097× |
| 1,000,003 | 968 µs / 2.261× | 1,484 µs / 1.398× | 1,103 µs / 1.781× |

Cells show median wall time for **all sixteen** and the ratio of
`tile4` median to QMask median. A ratio of 1.25 or better was required
in every primary group. The two primary paired losses were both at the
larger N: clustered trial 3 (0.915×), quartic trial 1 (0.705×), using
zero-based trial numbers. Fast medians do not imply every batch wins.

The held-out hostile cases at 262,144 sites give a boundary on the result:

* Clustered sites and uniform queries: 346 µs, 1.970× vs `tile1`, 5/5 wins.
* Every site tied around the same query: 7,293 µs, 0.193× vs the
  AVX-512 raw512 distance scan, 0/5 wins.
* Distant prefix of 65,536 sites followed by useful sites: 7,248 µs,
  0.206× vs AVX-512 stream8, 0/5 wins.

Each of the latter two constructions admits every pair through the frozen
tables. The lookup and per-bit refinement can cost substantially more than
a full vectorized scan. By contrast, on the primary laws the typical
case favors sharing admissions across queries, not just minimizing the
number of exact norms. See the untimed work test for examples where
the transposed competitor computes much fewer complete distances.

The candidate and all five fused alternatives charge a single coordinate
check per site for the entire batch. Repeated controls invoke existing
checked single-query scans under a single timer; they validate each
time. The 24 repeated kernels are a distinct comparison, **not** a
replacement for the fastest of the five fused methods. The six SIMD
kd-tree and six non-kd baselines pay construction before answering all
sixteen; their timers stop before destruction. `build_ns` is a separately
recorded index-construction split only. For unindexed methods it is zero:
all their setup, including the query-map builds, is in total latency.
Medians of build and post-build times need not sum to the total median.

The test uses one shared Linux x86-64 host (Xeon Platinum 8573C), CPU 0,
GCC 14.2 and two separately built direct-scan widths. Five independently
seeded paired trials per group, no repeated timing campaigns or warmups.
A 128 MiB buffer is touched before each call for cache conditioning;
this is not guaranteed DRAM-cold access. Timing ratios are descriptive
sample medians, not confidence intervals or claims across machines.
Every wall/CPU row retains all observations, including scheduling noise.

## Reproduction and offline verification

From `nearest_neighbor/oneshot/` with the frozen checkout:

```sh
# Audit the public evidence only. No C++ execution or timing.
sha256sum -c qmask-freeze.sha256
sha256sum -c qmask-campaign.sha256
python3 -B qmask_report.py qmask-results
```

The verifier reconstructs the complete paired shuffle using a Python
MT19937-64 implementation. It checks raw evidence hashes, the recorded
runner identity, seed, order, time splits, and every returned (ID, d²)
against the saved unsigned-128 exhaustive oracle. A 64-bit FNV-1a digest
of ascending query-order pairs (little-endian four-byte ID, eight-byte
distance) is only a consistency check; exact comparisons use full values.
The summary, family ratios and medians are regenerated and compared to
the stored files. In the medians file, wins and ties are those of the
fixed candidate against that row; in groups they are strict wins against
all controls in the family on the same trial. Ratios above one favor the
candidate.

For an independent replication on a matching host with Linux,
GNU coreutils, taskset, Python 3 and binutils, use a **new** directory:

```sh
sh qmask_once.sh prepare my-qmask
sh qmask_once.sh run my-qmask
python3 -B qmask_report.py my-qmask
```

Preparation compiles and verifies actual vector widths, then compares all
1,890 slot predictions without constructing a single fixture or calling
a search. The second step refuses an existing start marker, limits the
process to 300 wall seconds and aborts on a single answer mismatch.
Runs that fail to complete are unscored. The third step never invokes
the benchmark. The original campaign used the hashes recorded with the
evidence; do not pool independent runs with it.
