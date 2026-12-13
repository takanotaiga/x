# Trusted-finite binary32: hosted exact first answer

[Hosted run 49143387218](https://github.com/takanotaiga/x/actions/runs/49143387218)
at `df28e9de9cf6f1f0bb48dad3f87631a770684990). One pinned logical CPU
per slot, GCC 13.3.0, three fixed seeds, two sizes, three distributions,
seven paired rounds. Both slots passed 6,291 oracle checks per method
for 15 methods, including exact ties, invalid queries, ragged lengths
and fallback under nondefault floating environments.

The caller already guarantees **finite sites in three separate binary32
columns**. Every scored method uses the same precondition and checks
the query and shape; none adds site validation, indexing or packing.
Every answer is ordered by exact dyadic squared distance, then original
ID. Do not compare these times to checked binaries or interleaved AoS
as though the contracts were identical. See [method and controls](../TRUSTED32.md).

Each entry is the median of three seed ratios to the named, fastest
control group, with the best control determined per seed. The last
group includes the two close queue alternatives. Values above 1 favor
the candidate and no values are pooled across the CPU slots.

| Slot | N | Distribution | vs 12 direct | vs all 14 |
|:--|--:|:--|--:|--:|
| Intel 8573C, forced AVX2 | 262144 | clustered | 1.620× | 1.050× |
| Intel 8573C, forced AVX2 | 262144 | skew | 1.780× | 1.089× |
| Intel 8573C, forced AVX2 | 262144 | uniform | 1.358× | 0.955× |
| Intel 8573C, forced AVX2 | 1000003 | clustered | 1.674× | 1.049× |
| Intel 8573C, forced AVX2 | 1000003 | skew | 1.613× | 1.009× |
| Intel 8573C, forced AVX2 | 1000003 | uniform | 1.663× | 1.037× |
| AMD EPYC 9V45, native AVX-512 | 262144 | clustered | 1.581× | 1.060× |
| AMD EPYC 9V45, native AVX-512 | 262144 | skew | 1.514× | 1.236× |
| AMD EPYC 9V45, native AVX-512 | 262144 | uniform | 1.105× | 1.002× |
| AMD EPYC 9V45, native AVX-512 | 1000003 | clustered | 1.845× | 1.090× |
| AMD EPYC 9V45, native AVX-512 | 1000003 | skew | 1.729× | 1.020× |
| AMD EPYC 9V45, native AVX-512 | 1000003 | uniform | 1.418× | 1.016× |

The candidate beats the direct set on 35 of 36 seed medians. Including
its close variants it wins 28 of 36 seed medians and loses the
262,144-point AVX2 uniform distribution median. It still visits the
entire selected first column. Second/third counts cover admitted
coordinate slots, not cache or DRAM counters. On each 126-answer
campaign no ambiguous comparisons needed dyadic replay in this regular
population, although the final distance was computed exactly every time.

From `nearest_neighbor/oneshot`:

```sh
for arch in avx2 native; do
  unzip -oq trusted32-hosted/trusted32-$arch.zip -d /tmp/x-tr-$arch
  python3 -B trusted32_report.py --campaign /tmp/x-tr-$arch/trials/*.csv
done
```

| Original artifact | SHA-256 |
|:--|:--|
| [forced AVX2](trusted32-avx2.zip) | `f4ae6c0e0d85df64445c83fb9abb8e57fe1482bda75cc1514909990af8a18e75` |
| [native](trusted32-native.zip) | `2d032cbbec555dc830633fa5c1389992d6402770a0fd790b7998caa94244981e` |
