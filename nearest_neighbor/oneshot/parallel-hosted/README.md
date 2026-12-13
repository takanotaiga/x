# Raw AoS first-query parallel pilot

[Hosted run 49139723452](https://github.com/takanotaiga/x/actions/runs/49139723452)
at `9f57886deb1c90a09ae5dac3ee61cefdcda95523`. Inputs use the same
interleaved XYZ array as the serial benchmark; none are packed or indexed.
Protocol, control definitions, fixed seeds, thread costs and validation
are in [PARALLEL.md](../PARALLEL.md). Each measured row compares same-host,
same-affinity methods on the same input. Four-core slot four-a skipped:
its assigned CPUs did not expose four distinct physical cores. The two
two-core trials used GCC 13.3.0 and different ISAs. Do not pool the hosts.

Median of nine seed/law ratios per size and mode, followed by win counts.
A ratio above one favors the candidate.

| Two-core host and candidate | Mode | N | vs fastest parallel control (wins) | vs fastest serial (wins) |
|:--|:--|--:|--:|--:|
| Xeon 6975P-C, AVX-512 stream8 | Fresh launch/join | 262,144 | 0.984× (4/9) | 1.067× (6/9) |
| Xeon 6975P-C, AVX-512 stream8 | Fresh launch/join | 1,000,003 | 0.930× (2/9) | 1.300× (7/9) |
| Xeon 6975P-C, AVX-512 stream8 | Existing pool | 262,144 | 0.936× (2/9) | 0.553× (0/9) |
| Xeon 6975P-C, AVX-512 stream8 | Existing pool | 1,000,003 | 0.980× (3/9) | 1.160× (9/9) |
| EPYC 7763, AVX2 window | Fresh launch/join | 262,144 | 1.012× (7/9) | 0.845× (0/9) |
| EPYC 7763, AVX2 window | Fresh launch/join | 1,000,003 | 0.948× (1/9) | 1.178× (9/9) |
| EPYC 7763, AVX2 window | Existing pool | 262,144 | 1.158× (9/9) | 0.997× (4/9) |
| EPYC 7763, AVX2 window | Existing pool | 1,000,003 | 1.023× (5/9) | 1.316× (9/9) |

Two cores can beat one on large inputs, but the fastest same-budget
parallel controls usually won on the Intel slot. An already-running pool
excludes pool startup/stop and is not a raw first launch result. None of
the measurements are an algorithmic complexity improvement or a reason
to change the default.

From `nearest_neighbor/oneshot`:

```sh
for slot in two-a two-b; do
  unzip -oq parallel-hosted/$slot.zip -d /tmp/x-parallel-$slot
  python3 -B parallel_report.py --campaign /tmp/x-parallel-$slot/trials/*.csv
done
```

Archive digests from GitHub:

| Artifact | SHA-256 |
|:--|:--|
| [two-a](two-a.zip) | `9fe052cbdf4e57d875c6e867c2fb13bb3f8fcd641c90371100fd345e5f4fb0ad` |
| [two-b](two-b.zip) | `8a9ecb0853f3c8d23561b965a7a8558974145950a3166f147abdf0d27e51d` |
| [four-a, skipped](four-a.zip) | `3ad7e4ef6990524c2e07500ea4913966d9ec9211052b7c7c34f2f8c443d95628` |
