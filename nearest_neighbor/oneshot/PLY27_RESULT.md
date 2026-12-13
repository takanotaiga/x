# Synthetic PLY27: no material win

[Fixed protocol](PLY27_SYNTHETIC.md) · [Method definitions](FUSED32.md) ·
[Aggregate timings and hashes](ply27-synthetic.txt)

The fixed four-record filter won **1 of 9** median comparisons against
all seven alternatives, by less than 1% in its sole winning group.
It was fastest on 12 of 63 paired query/regime trials. Each group's
strongest alternative was another fused path with the same validation,
byte decoder and zero additional dynamic XYZ allocation. Fused4 won 5 of 9
against just the best whole-column method and 4 of 9 against the tiled
one. This does not justify a new run on any measured cloud.

One generated sphere, 342,153 synthetic records (9,238,486 bytes),
342,132 retained. **No measured records read, no downloads and no timing
retries.** The pre-supplied query and 21 exclusions came from the fixed
synthetic streams. Every method was timed with its own source SHA-256,
schema, finiteness, omission and ID handling. All **504** answers
matched the independent integer oracle including all nine squared-distance
words and the original ID. One logical CPU (0) on a shared Xeon Platinum
8573C, GCC 14.2.0, optimized native AVX-512 and SHA-NI. These measurements
are separate from the [sanitizer exception](PLY27_SANITIZER.md).

## First-answer medians

Ratios are other-method wall median divided by the fixed fused4 wall
median; above 1 favors fused4. Each row uses seven matched queries.
The last column counts trials beating all seven alternatives. The
[aggregate file](ply27-synthetic.txt) includes CPU medians, every other
method, and requested dynamic buffer sizes. No fastest-profile switching.

| Queries | Input | fused4 ms | Other fused × | Whole columns × | Tiled × | Best other × | Wins / 7 |
|:--|:--|--:|:--|:--|--:|--:|--:|
| surface | resident | 16.318 | cube16 0.990 | cols_rivet 1.013 | 1.009 | 0.990 | 1 |
| surface | warm | 16.341 | cube16 0.991 | cols_rivet 0.999 | 0.999 | 0.991 | 2 |
| surface | file | 17.149 | full16 0.988 | cols_cube 1.009 | 1.057 | 0.988 | 2 |
| interior | resident | 16.764 | full16 0.945 | cols_full 0.953 | 0.984 | 0.945 | 0 |
| interior | warm | 16.282 | cube16 0.995 | cols_full 1.006 | 1.026 | 0.995 | 1 |
| interior | file | 18.384 | cube16 0.934 | cols_full 0.971 | 0.954 | 0.934 | 0 |
| exterior | resident | 16.715 | full16 0.979 | cols_rivet 0.997 | 0.997 | 0.979 | 2 |
| exterior | warm | 16.179 | full16 1.009 | cols_rivet 1.014 | 1.038 | 1.009 | 2 |
| exterior | file | 17.746 | full16 0.958 | cols_rivet 1.009 | 0.994 | 0.958 | 2 |

## Common costs

Standalone median diagnostics were 16.167 ms for conditioned-resident
SHA-256, 15.637 ms for warm SHA-256 and 1.321 ms to open, allocate,
read and close the local file. The diagnostic read validated and freed
its buffer afterwards; the scored file calls included buffer release.
The SHA-only median as a percentage of the corresponding fused4
median was:

| Query group | Conditioned resident | Warm resident |
|:--|--:|--:|
| Surface | 99.08% | 95.69% |
| Interior | 96.44% | 96.04% |
| Exterior | 96.72% | 96.65% |

These are ratios of **independent** medians, not a profiler's share
of time inside a call. No separate file-to-hash measurement was taken,
so no hash fraction is assigned to the file path. Standalone local
read time was 7.19–7.70% of the file-call medians, again not additive.
Never subtract the hash-only median to estimate another routine's
runtime. Shared work is comparable to the whole search call; small
differences do not demonstrate a stable parsing gain. A file was
created and synced for this test, but its contents may have remained
in the OS page cache. This is not a cold-disk measurement.

For resident or warm bytes, all four fused approaches requested zero
dynamic XYZ bytes, versus 24,576 for tiled and 4,105,584 for whole
columns. For file calls add 9,238,486 bytes for the source buffer.
These are requested peak payloads, not RSS or measured memory traffic.
No method is sublinear. Avoiding whole-column materialization saves
space but is not unique to the candidate.

The fixture SHA-256 covers the exact generated file. The second digest
covers 21 binary32 query triples in family/trial order followed by the
21 sorted excluded source ordinals as 32-bit integers, little-endian.
No result is claimed for the measured file or its body. The full raw synthetic columns and query coordinates are not published.

