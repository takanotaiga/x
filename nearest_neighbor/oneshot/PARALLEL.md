# Parallel first answer over raw XYZ

A separate C++20 opt-in path. No point copy, padding, build, shared
incumbent or index. The original [single-thread API](README.md) is
unchanged. Parallelism seeks a shorter critical path; it does **not**
reduce asymptotic work or settle the single-core target.

```cpp
#include "parallel.hpp"
// points: std::vector<xnn::Point>, q: xnn::Point
auto a = xnn::parallel::launch(points, q, 2);  // caller + one new worker
xnn::parallel::Pool pool(2);                   // no input, park one worker
auto b = pool.nearest(points, q);              // may pass a different span
```

The ordinary API uses the original checked stripe per shard. The optional
fourth argument of `launch`, or third argument of `Pool::nearest`, accepts
a checked solver over a borrowed span. To use the AVX-512 profile below,
compile with `-DXNN_STREAM8 -march=native` and pass
`xnn::parallel::eight` as that argument. Compile and link with
`-std=c++20 -pthread -I..`. Use the same ISA and macro settings in all
translation units containing this API. A pool has one owner and one
request in flight; do not concurrently call it, destroy it or mutate
the input during a query. A supplied kernel must be safe on multiple
threads and return local IDs (sentinel for empty shards).

## Exactness and lifecycle

P in [1,64] **includes the caller**. Shard i is the half-open range
[floor(iN/P), floor((i+1)N/P)). Every raw point occurs exactly once.
Each shard validates its sites, computes a local exact minimum with
local-ID ties, and adds its starting offset to the ID. The global
minimum of these (distance², original ID) pairs is the same as the
serial answer: the offset preserves ordering within a shard, and the
shards partition the input. Empty shards contribute only the sentinel.
The input contract is unchanged: signed 30-bit coordinates, at most
2²⁹ points. The query and overall length are checked up front. Even a
zero-distance hit does not skip validation of other shards.

* **launch** starts P−1 new `std::jthread` workers inside the call,
  scans shard zero on the caller, joins, reduces, and destroys the
  workers before returning. Slot allocation, thread creation, startup,
  synchronization, joins and teardown are timed. A partial thread
  creation failure unwinds via RAII. This measures a real one-call
  launch, not a fresh operating-system process per trial.
* **pool** has P−1 reusable workers. Its constructor waits for all
  workers to reach the ready point. A release/acquire generation counter
  publishes one immutable job; workers use `atomic::wait` while idle,
  write separate cache-line-aligned slots and publish completion.
  The caller waits for every acknowledgement before touching the result,
  clearing the span or advancing to the next generation. The generation
  wraps without reusing the previous value, and only one job is pending.
  Initial setup and final stop/join are recorded once per group, **not**
  in the query times. A ready pool is a different deployment assumption.
* Both paths catch worker errors and rethrow on the caller after the
  other shards finish. Each query starts afresh, including the local
  seed in each nonempty shard. Total work Θ(N+P), O(P) additional
  scheduler state plus worker stacks, idealized scan span O(⌈N/P⌉)
  plus scheduling and O(P) serial launch/reduction. Memory bandwidth
  can erase any speedup; local cutoffs can increase exact work.

## Tests and bounded smoke

From `nearest_neighbor/oneshot/`:

```sh
sh parallel.sh --portable   # C++20, no optional SIMD benchmark needed
sh parallel.sh              # Linux x86, AVX2, GCC and binutils
./parallel launch 2 8193 1 678983 > launch.csv
./parallel pool   2 8193 1 678983 > pool.csv
python3 -B parallel_report.py launch.csv pool.csv
python3 -B parallel_report.py parallel-smoke/native/*.csv
python3 -B parallel_report.py parallel-smoke/avx2/*.csv
```

The portable API check covered 480 random pool queries and the native
check 960, plus independent launches, extreme values, ties across shard
boundaries, empty shards, exceptions on workers and pool reuse after
failure, with thread budgets 1, 2, 3 and 4. All 19 native and 8
forced-AVX2 kernels passed an additional 209 and 88 respective cases
through **both** schedulers, plus invalid-site and tie checks. The native
API check also passed ASan and UBSan (leak detection disabled).

[Smoke trials](parallel-smoke/) used **two threads sharing one logical
CPU**, not two cores, on a virtual Xeon Platinum 8573C with GCC 14.2.
Only one round per law at N=8193. Native (seed 678983) lost all six
same-budget comparisons; forced AVX2 (seed 937, `sh parallel.sh --avx2`)
won six, but **every** parallel smoke result for the selected profiles
lost to the best direct single-thread scan. This is a correctness and
harness check only, not performance evidence. No forced-ISA result
stands in for the fastest native method.

## Predeclared independent campaign

Run **each** host and thread budget in its own new directory. Use
`lscpu -e=CPU,CORE,SOCKET` and the process's allowed affinity mask to
select distinct cores if available. The mask restricts all threads;
individual workers are not pinned to specific CPUs. Do not run
unrelated timed jobs on those CPUs concurrently.

```sh
sh parallel.sh
taskset -c 0,1 sh parallel_run.sh 2 measured2      # replace with available IDs
# Optional independent four-logical-CPU budget if available:
# taskset -c 0,1,2,3 sh parallel_run.sh 4 measured4
python3 -B parallel_report.py --campaign measured2/*.csv
```

P=2 primary; P=4 separate optional test. N=262144 and 1000003, seeds
678983, 924181, 415843, seven paired rounds per size, seed, mode and
law (uniform, clustered, quartic skew). Only the small smoke used
seed 678983 before the campaign, with a different N and query sequence.
The driver runs separate processes for launch and pool; each process
interleaves serial and P-thread kernels in a deterministic shuffled
order per round. Every timed call gets the same **original AoS** and
one query per round, after a 128 MiB conditioning sweep by the caller
(not assured cache coldness). Every answer is verified by brute force
outside timing. The primary profile's full-distance count is replayed
separately, using the same shard boundaries, and checked against the
actual answer. `cpu_ns` is a supplementary process CPU measurement;
rankings use wall time.

Controls come directly from [the cross-width harness](STREAM8.md).
The build generates temporary headers changing only
`std::vector<Point>` to `std::span<const Point>` in the parameter types
of `cross.hpp`, `raw_scan.hpp`, and `raw_pairs.hpp`; the kernel bodies are
unchanged. The same scheduler, validation and borrowing rules apply to
candidate and controls. The AVX2 object is checked for YMM and absence
of ZMM/mask registers. Native AVX-512 hosts keep **both** ISA families
in the same process, including the two interleaved direct scans.

* Fixed target: AVX-512 [stream8](STREAM8.md) if supported, otherwise
  AVX2 window. No per-law, per-budget or post-hoc profile choice.
* **direct P ×** is the minimum median of 14 same-budget direct scans
  (7 on an AVX2-only machine) divided by the fixed candidate median.
  This, not speedup against serial execution, is the primary comparison.
  **wins** counts trials beating every P-thread direct scan at once.
* **direct 1 ×** uses the best serial direct median. **self 1 ×**
  uses the candidate's serial median. **best other P ×** includes all
  other P-thread profiles, including the alternative stripe kernels.
  Values above one favor the candidate. **full 1/P** reports median
  exact-distance evaluations for the same candidate at both budgets.
  Pool setup and stop are identical group-level fields repeated in
  each CSV row, not per-query charges. Never pool host or ISA regimes.
