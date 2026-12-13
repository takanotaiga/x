# JointRing reporting addendum · 2026-12-13 UTC

This constraint is recorded **before the first timing**. The original
[proposed gate](ORGANIZED_GATE.md) is unchanged. This is one bounded
synthetic campaign. It cannot establish an arbitrary-order AoS result.

* Report JointRing relative to the **fastest median of all four other
  structured methods** in every group: rings, window, planes and dual.
  Outperforming rings alone is not evidence of beating the strongest
  geometry-aware alternative. Do not recommend a larger replication
  if another structured method takes most of the proposed wins.
  In particular, require a strict win over the best other structured
  median in both corner groups as well as all original conditions.
  Interpret "within 10%" as candidate time ≤1.10 × ring time.
* Keep geometry-checked methods in a different table. These methods
  execute a complete camera-contract audit inside each timed call.
  The checked direct alternative is admission plus the trusted full
  SIMD scan with 256-site prefetch. Raw methods have their own
  signed-coordinate validation, not a camera audit. Do not treat one
  contract's ranking as another contract's speedup.
* 37 methods × 2 depth laws × 4 query classes × 7 trials = 2,072
  timed answers. No practice trials, repeated queries for warmup,
  early dropping or second campaigns. Store the exact hit ID, squared
  distance, oracle ID, oracle squared distance and check result for
  every call. Any mismatch or timeout is incomplete and **unscored**.
* CPU 0 only, synthetic reference generation outside the search timer.
  A single continuing mt19937_64(2421479) shuffles the reset method
  list via Fisher–Yates and unsigned rejection sampling. Use the
  declared source order (uniform, quartic; inside, corner, front,
  behind). A 128 MiB conditioning buffer is touched before each call.
  Report median wall and thread CPU times in ns. Wall-time ratios use
  unrounded values; ties are not wins. Counts of paired wins versus
  every individual alternative accompany wins over the whole group.
  Index timing begins before construction, includes one query, and
  stops before destruction. No parsed image, index, calibration
  fitting or optional site audit is shared between timed calls.
  The input is the generated 12-byte-per-pixel frame itself.
* The benchmark process, including setup and logging, is limited to
  300 wall seconds. The wrapper verifies the frozen sources and
  recorded executable identity, then refuses an existing run marker.
  An incomplete attempt will not be restarted.

## Reproduction in an independent environment

From `nearest_neighbor/oneshot/`, prepare in a fresh output directory
on the CPU/ISA specified by the gate. All source and protocol hashes
are checked before launch; compiling does not time any queries. The
runner needs GCC 14.2, Linux x86-64 with AVX2 and AVX-512F+VL, CPU 0
allowed, binutils and GNU coreutils.

```sh
sh organized_once.sh prepare my-output
sh organized_once.sh run my-output
python3 -B organized_report.py my-output
```

For an offline audit of the published logs run only the final command
with the path to their directory. The analysis reads the record and
never invokes the benchmark.
