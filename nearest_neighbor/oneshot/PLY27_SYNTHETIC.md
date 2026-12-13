# PLY27 fixed synthetic smoke

This protocol was fixed before timing. It tests the eight existing
[PLY27 methods](FUSED32.md), unmodified, with **synthetic bytes only**.
It never accesses the measured object or any caller-supplied file.
The [default sanitizer exception](PLY27_SANITIZER.md) remains open;
these are separate optimized, non-sanitized builds.

## One fixture and fixed queries

* Generate 342,153 independent points on a unit sphere in sequence,
  seed 1,987,381. Use C++ `mt19937_64` and
  U = (top 24 random bits + 0.5) / 2²⁴. Reject a vector of three
  independent 2U−1 components unless its squared length is in (0,1].
  Divide by its length in binary64, round once to binary32. No sorting
  or rescaling of the reference sequence. Emit a synthetic 355-byte
  header and 27-byte XYZ, RGB and normal records. Non-position fields
  are zero. The test has no natural colors or normals.
* Draw exactly 21 unique-position ordinals without replacement in a
  separate stream, seed 1,987,382, using unbiased unsigned rejection
  sampling. Exclude the same 21 for all methods and all queries,
  leaving 342,132 sites. The first seven draws are surface queries.
  Seven independent interior queries (seed 1,987,383) are uniform in
  the ball of radius 0.9. Seven exterior queries (seed 1,987,384) use
  independent uniform directions with radial distance 1.1 + 0.9U.
  Require distinct queries, no retained-site matches and 21 nonzero
  exact answers. Stop on failure. Generate data, expected digest,
  sorted omission list and queries before timing. In every call, apply
  omissions, validate them and verify the full source again.
* The expected SHA-256 comes from the independent scalar implementation,
  cross-checked against the SHA-NI path. Publish only aggregate timings
  and hashes. Verify complete squared distances and original IDs against
  the 18-limb oracle after all timed methods on each query.

## Fixed comparisons

On one Xeon Platinum 8573C logical CPU 0, GCC 14.2.0 native x86-64,
strict FP, no contraction. For each query run each method once per
regime. Start with `fused4`, `full16`, `cube16`, `partial`, `cols_full`,
`cols_cube`, `cols_rivet`, `tile_full`. Shuffle by Fisher–Yates with
a continuing independent stream seeded 2,093,881; visit regimes in
cyclic order starting at global query number modulo three.

1. **resident**: touch one 64-byte line at a time in a separate 128 MiB
   buffer before each call on the pre-existing byte span. This is not
   a guarantee of cold cache.
2. **warm**: touch the source every 64 bytes immediately before each
   call on the pre-existing span. No claim that all bytes fit in L1/L2.
3. **file**: use the separate 128 MiB conditioning pass and charge
   open, size check, allocation, read to EOF, close, and buffer release
   inside the call. Use a newly created synthetic file in the current
   directory, written, synced and closed before timing; open afresh
   each time. This exercises the local filesystem, potentially entirely
   page cached, not a promised physical-disk benchmark.

All three headlines include the full same SHA-256 and identity check,
schema and all finite checks, extraction, omission handling, exact search
and output, temporary allocation and release. No timing corrected by
subtraction. Record wall and CPU medians, paired fastest counts, and
peak requested dynamic buffer bytes for the search call separately
from the common source span. Exclude allocator bookkeeping, stack,
OS page cache, global fixture, conditioning buffer and oracle. Dynamic
sizes are derived from the explicit allocations, not process RSS.

For each regime and family use the smallest competing median divided
by the **fixed** fused4 median. Report the best other fused control
(full16, cube16 or partial), best whole-column alternative, tiled
control and best overall. A paired win means faster than all seven
competitors on that query. Seven trials per row, 504 timed answers
in total. No profile selection, reruns for noise, omitted families,
host pooling or claim of a universal speedup.

After all scored answers, record seven separate conditioning-matched
SHA-256-only warm and resident calls plus seven file-read-only calls.
These diagnostic times are not exact-neighbor scores; they only
indicate whether unavoidable common work may dominate. No real case
is authorized by this protocol.

## Reproduction

Use a new working directory for the temporary synthetic file. Compile
from `nearest_neighbor/oneshot/` beside the previously documented
headers on a supported Linux x86 target. The program accepts no
filenames and removes its own temporary file.

```sh
g++ -std=c++20 -O3 -march=native -ffp-contract=off -Wall -Wextra -Werror ply27_synthetic.cpp -o ply27_synthetic
taskset -c 0 ./ply27_synthetic
```
