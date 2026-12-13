# Native-column exact first-answer hosted check

[Workflow run 49137683694](https://github.com/takanotaiga/x/actions/runs/49137683694)
ran the frozen Rivet design and all 13 alternatives on two independent hosted
CPUs. The source snapshot was `53723eceab6c9ef9200476c9c93baecb1ad06de6`.
Each slot used one pinned logical CPU, identical fresh seeds 560827, 922021
and 721439, and 11 paired rounds per size, seed and distribution. All
results are for already-columnar signed 32-bit inputs; no layout conversion
or index build was done. See [contract and baseline definitions](../COLUMNS.md).

On both hosts there were 19,435 standalone exhaustive-oracle tests per
kernel and 47,124 timed and repeat answers compared with 128-bit exhaustive
arithmetic. Rivet beat the best of 11 distinct controls by **1.32–1.93×**
across group medians, winning every seed median against those 11. Two
other variants of the same sparse queue sometimes won; the right-hand
comparison in the tables includes them. These results do not describe raw
interleaved input or a universal complexity improvement.

Replay with Python 3 from `nearest_neighbor/oneshot`:

```sh
for slot in 1 2; do
  unzip -oq column-hosted/slot-$slot.zip -d /tmp/x-rivet-slot-$slot
  python3 column_report.py /tmp/x-rivet-slot-$slot/*.csv
done
```

Archives retain all original trial rows and host/compiler metadata.

## Slot 1: AMD EPYC 9V74 80-Core Processor

[Original archive](slot-1.zip) SHA-256: `0f940f20925ab75545d2d9ab5c1049816ea1a97e8ad6f986820db0ec3572492d`

| N | law | Rivet µs | full × | controls × [range] | all others × [range] | controls beaten | all beaten |
|--:|:--|--:|--:|--:|--:|--:|--:|
| 262144 | clustered | 39.13 | 2.118 | 1.369 [1.276, 1.535] | 0.924 [0.825, 1.052] | 30/33 | 9/33 |
| 262144 | skew | 38.88 | 2.129 | 1.656 [1.501, 1.678] | 1.145 [1.101, 1.388] | 31/33 | 23/33 |
| 262144 | uniform | 46.72 | 1.790 | 1.323 [1.294, 1.348] | 1.035 [0.950, 1.046] | 30/33 | 20/33 |
| 1000003 | clustered | 170.27 | 1.904 | 1.399 [1.197, 1.531] | 0.803 [0.793, 0.863] | 21/33 | 6/33 |
| 1000003 | skew | 122.38 | 2.562 | 1.789 [1.208, 1.879] | 0.987 [0.918, 1.043] | 29/33 | 13/33 |
| 1000003 | uniform | 164.22 | 1.926 | 1.479 [1.122, 1.540] | 0.891 [0.685, 1.004] | 19/33 | 11/33 |

| N | law | second-axis values | full distances | first CPU × | warm wall × | vs fixed × | vs branched × |
|--:|:--|--:|--:|--:|--:|--:|--:|
| 262144 | clustered | 18384 | 224 | 1.341 | 1.557 | 0.924 | 1.115 |
| 262144 | skew | 20048 | 200 | 1.595 | 1.525 | 1.462 | 1.145 |
| 262144 | uniform | 79616 | 425 | 1.319 | 1.362 | 1.035 | 2.248 |
| 1000003 | clustered | 54963 | 256 | 1.395 | 1.500 | 0.814 | 0.946 |
| 1000003 | skew | 36643 | 222 | 1.774 | 1.653 | 1.333 | 0.987 |
| 1000003 | uniform | 226131 | 511 | 1.476 | 1.546 | 0.891 | 1.712 |

## Slot 2: AMD EPYC 9V45 96-Core Processor

[Original archive](slot-2.zip) SHA-256: `52dfba8d38e758e9269ad33a0529f6a0985738c6956e463b454ab1992ebc1bc4`

| N | law | Rivet µs | full × | controls × [range] | all others × [range] | controls beaten | all beaten |
|--:|:--|--:|--:|--:|--:|--:|--:|
| 262144 | clustered | 28.87 | 1.649 | 1.525 [1.402, 1.713] | 0.946 [0.900, 0.975] | 31/33 | 9/33 |
| 262144 | skew | 30.62 | 1.600 | 1.600 [1.585, 1.724] | 1.222 [1.191, 1.343] | 30/33 | 17/33 |
| 262144 | uniform | 37.80 | 1.448 | 1.421 [1.403, 1.427] | 0.985 [0.982, 1.001] | 30/33 | 16/33 |
| 1000003 | clustered | 90.93 | 1.950 | 1.726 [1.576, 1.763] | 1.022 [1.001, 1.167] | 31/33 | 21/33 |
| 1000003 | skew | 89.89 | 1.965 | 1.927 [1.612, 1.944] | 1.087 [1.075, 1.210] | 31/33 | 16/33 |
| 1000003 | uniform | 123.59 | 1.569 | 1.490 [1.328, 1.597] | 0.926 [0.865, 1.020] | 31/33 | 12/33 |

| N | law | second-axis values | full distances | first CPU × | warm wall × | vs fixed × | vs branched × |
|--:|:--|--:|--:|--:|--:|--:|--:|
| 262144 | clustered | 18384 | 224 | 1.452 | 1.246 | 0.946 | 1.174 |
| 262144 | skew | 20048 | 200 | 1.594 | 1.221 | 1.222 | 1.343 |
| 262144 | uniform | 79616 | 425 | 1.400 | 1.070 | 0.985 | 1.985 |
| 1000003 | clustered | 54963 | 256 | 1.722 | 1.303 | 1.022 | 1.164 |
| 1000003 | skew | 36643 | 222 | 1.930 | 1.328 | 1.314 | 1.112 |
| 1000003 | uniform | 226131 | 511 | 1.480 | 1.192 | 0.926 | 1.820 |
