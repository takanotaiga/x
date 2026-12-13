# Experiment: eight interleaved memory streams, one CPU thread

This is **opt-in**. The public `xnn::stream::nearest` still uses one
contiguous run. The question is whether exposing several independent
memory streams helps a bandwidth-limited scan. The experiment changes
the visitation order, not the number of raw sites read.

After the normal 32-point seed, `stream8` divides the largest multiple
of 512 remaining points into eight equal, non-overlapping contiguous
runs. Process one 64-point group from each in round-robin order with
a 128-site prefetch distance. Scan the remaining tail once. Each group
uses the usual four-way [stripe fold](README.md), and every candidate
keeps its original ID. A later run can be visited before an earlier
lower-ID site, so equality is not enough to stop or prune. No worker
threads, index, transformed coordinates or per-host dispatch.

An exploratory development run (seed 42719) compared splitting into
two, four or eight runs, different prefetch strides and targets, and
one- or two-block masking. Eight runs was the only split profile that
beat the best ordinary direct control median in all six development
size/law groups. The profile was fixed before the new seeds below;
development times are not included. The validation protocol extends the
[paired-width campaign](CROSS.md) with three kernels:

- `stream8`: the fixed AVX-512 stripe candidate.
- `raw8x16` and `raw8x64`: checked, exhaustive AVX-512 scans also
  split into eight streams, using the same lookahead and either 16-
  or 64-site groups before switching runs. Their horizontal min logic
  handles equal distances explicitly because of out-of-order IDs.

The original twelve direct controls, including AVX2 checks, remain.
All nineteen methods share one raw vector and one set of queries.
The strongest direct control is chosen independently per seed and
metric from **fourteen** alternatives. Three fresh seeds (316037,
262019, 998917), three distributions, two sizes, eleven paired rounds.
One conditioned first result and 16 repeated answers per method and
round are checked against brute force. The separate 10,688-query test
also covers reordering around stream boundaries, equal minima and
invalid coordinates.

From `nearest_neighbor/oneshot/`, on a Linux host with AVX2 and
AVX-512F+VL, GCC and binutils:

```sh
sh cross.sh --stream8
./cross8 8193 2 937 > stream8-smoke.csv
taskset -c 4 python3 cross.py measured8 --stream8
python3 cross.py measured8 --stream8 --replay
python3 cross.py stream8-results --stream8 --replay  # bundled run
```

Use an available logical CPU, or omit `taskset`. The ordinary
`sh cross.sh` and `python3 cross.py measured` do not enable this
experiment. Keep the new trial directory separate from other runs.

## Held-out results

[All paired trials](stream8-results/). One shared host, not a pooled
cross-machine estimate. “Wins” count individual trials when `stream8`
beat **all fourteen** direct controls.

### INTEL(R) XEON(R) PLATINUM 8573C; CPUs [4]; g++ (Debian 14.2.0-19) 14.2.0

First answer, wall clock, median of per-seed µs or ratios. Ratios >1 favor the indicated candidate. Best direct is independently the lowest of 14 control medians on each seed.

| N | law | best AVX2 µs | best AVX-512 µs | stream8 µs | stream8 × [range] | window512 × | window2 × | mask3 × | min3 × | stream8 wins |
|---:|:--|--:|--:|--:|--:|--:|--:|--:|--:|--:|
| 262144 | uniform | 136.86 | 101.90 | 96.15 | 1.062 [1.045, 1.375] | 1.026 | 0.902 | 1.040 | 1.031 | 25/33 |
| 262144 | clustered | 137.34 | 103.73 | 95.42 | 1.086 [1.041, 1.174] | 1.010 | 0.952 | 1.016 | 1.009 | 27/33 |
| 262144 | skew | 135.60 | 104.26 | 97.21 | 1.073 [1.034, 1.307] | 0.992 | 0.983 | 1.010 | 0.993 | 24/33 |
| 1000003 | uniform | 610.76 | 409.52 | 383.97 | 1.069 [1.036, 1.246] | 1.078 | 0.997 | 1.146 | 1.062 | 20/33 |
| 1000003 | clustered | 551.15 | 398.08 | 397.07 | 1.022 [0.905, 1.299] | 1.013 | 1.006 | 1.008 | 1.062 | 16/33 |
| 1000003 | skew | 589.91 | 389.91 | 383.96 | 1.015 [0.951, 1.203] | 0.995 | 0.910 | 0.994 | 0.940 | 19/33 |

Same fixed stream8 against fastest control for each metric:

| N | law | first CPU × | repeated wall × | repeated CPU × |
|---:|:--|--:|--:|--:|
| 262144 | uniform | 1.061 | 1.025 | 1.025 |
| 262144 | clustered | 1.082 | 1.018 | 1.018 |
| 262144 | skew | 1.082 | 0.963 | 0.962 |
| 1000003 | uniform | 1.073 | 1.014 | 1.014 |
| 1000003 | clustered | 1.020 | 1.006 | 1.006 |
| 1000003 | skew | 1.016 | 1.042 | 1.042 |

All six size/law medians favored `stream8` over the direct controls.
Two of eighteen seed medians still lost (million-site clustered 0.905×
and skew 0.951×). Against the **production stripe** rather than the direct
controls, the experiment won all nine seed medians at 262,144 sites,
but only six of nine at 1,000,003. These are modest, hardware-sensitive
changes, not a reason to switch the default or a guarantee of a win
across machines.
