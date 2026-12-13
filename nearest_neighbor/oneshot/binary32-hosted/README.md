# Exact binary32 hosted first-answer pilot

[Workflow run 49142391744](https://github.com/takanotaiga/x/actions/runs/49142391744)
used the fixed native-column corpus and exact dyadic candidate described
in [BINARY32.md](../BINARY32.md). The firmware-visible host CPUs, compiler
and affinity are in each archive. The native Intel slot used AVX-512;
the AMD slot used forced AVX2 and ran separately. The caller had three
binary32 columns already; there was no packing, conversion or index.

Every timed comparison used an equally exact result and finite-input
validation, not naive floating-point distance. An independent direct
oracle checked 6,224 cases per method on each ISA. Each slot measured
126 first answers across the two sizes and three laws. These are medians
of the nine seed/law ratios at each size. Values above one favor the gate.

| Host / binary | Sites | vs exact full scan | vs fastest exact direct (wins) |
|:--|--:|--:|--:|
| AMD EPYC 7763 / forced AVX2 | 262,144 | 1.741× | 0.923× (1/9) |
| AMD EPYC 7763 / forced AVX2 | 1,000,003 | 1.668× | 0.925× (0/9) |
| Intel Xeon 6975P-C / native AVX-512 | 262,144 | 1.041× | 0.998× (2/9) |
| Intel Xeon 6975P-C / native AVX-512 | 1,000,003 | 1.028× | 0.991× (3/9) |

The proposed gate did not beat the strongest equally exact direct scans
on any size/host median. No candidate comparison needed an ambiguous
dyadic fallback in these regular synthetic inputs, but each final
answer still included an exact dyadic result. The adverse vectors in the
standalone tests exercise cases where naive FP32 or FP64 gives a wrong ID.
These results do not apply to interleaved AoS input.

From `nearest_neighbor/oneshot`, reproduce the summaries:

```sh
for isa in avx2 native; do
  unzip -oq binary32-hosted/binary32-$isa.zip -d /tmp/x-b32-$isa
  python3 -B binary32_report.py --campaign /tmp/x-b32-$isa/trials/*.csv
done
```

| Original artifact | SHA-256 |
|:--|:--|
| [forced AVX2](binary32-avx2.zip) | `b18b30412558518c199ea1c8f7b210f805ff6beb26ff3ebc6095b01b6d2c2226` |
| [native](binary32-native.zip) | `a9081595d4c0c975d361de5d691cc9008855d57ac58321779a5b6f9cd702a0e6` |
