# JointRing: one synthetic pass

2,072 exact checks passed. Seven trials per group. Ratios above 1 favor JointRing; a paired win requires beating every method in that comparison set.

## Producer-guaranteed organized input

| Depth | Query | Joint ns | Best structured × | Rings × | Best trusted full × | Wins structured / full |
|:--|:--|--:|:--|--:|:--|--:|
| uniform | inside | 3022 | rings 0.925 | 0.925 | raw-pf 13.999 | 3 / 7 |
| uniform | corner | 2383 | dual 0.872 | 1.643 | raw-pf 17.388 | 2 / 7 |
| uniform | front | 6329 | rings 0.980 | 0.980 | raw-pf 6.568 | 4 / 7 |
| uniform | behind | 8928 | rings 1.010 | 1.010 | raw-pf 4.405 | 3 / 7 |
| quartic | inside | 2642 | rings 1.020 | 1.020 | raw-pf 15.497 | 3 / 7 |
| quartic | corner | 2522 | dual 0.935 | 1.496 | raw-pf 14.757 | 0 / 7 |
| quartic | front | 2219 | rings 0.996 | 0.996 | raw-pf 15.583 | 1 / 7 |
| quartic | behind | 2325 | planes 0.901 | 0.912 | raw-pf 15.246 | 1 / 7 |

## Complete geometry audit per call

| Depth | Query | Checked joint ns | Checked rings × | Checked full × | Wins vs both |
|:--|:--|--:|--:|--:|--:|
| uniform | inside | 196708 | 1.188 | 1.084 | 3 |
| uniform | corner | 215874 | 0.988 | 1.169 | 4 |
| uniform | front | 224424 | 0.939 | 0.977 | 3 |
| uniform | behind | 201620 | 1.114 | 1.408 | 3 |
| quartic | inside | 192079 | 1.000 | 1.102 | 3 |
| quartic | corner | 194900 | 0.965 | 1.069 | 3 |
| quartic | front | 185776 | 0.996 | 1.109 | 4 |
| quartic | behind | 185893 | 0.996 | 1.110 | 2 |

## Arbitrary-order controls on these same dense rasters

| Depth | Query | Best raw ns | Best kd, build + first ns | Best non-kd, build + first ns |
|:--|:--|:--|:--|:--|
| uniform | inside | AVX512F+VL:raw1024 39492 | kd256 8967426 | flat8 2560051 |
| uniform | corner | AVX512F+VL:raw1024 37964 | kd256 7958923 | facet8 2730444 |
| uniform | front | AVX512F+VL:raw1024 39782 | kd256 7215016 | flat8 2066962 |
| uniform | behind | AVX512F+VL:raw1024 37427 | kd256 7570441 | flat8 2264407 |
| quartic | inside | AVX512F+VL:raw1024 38031 | kd256 7024638 | flat8 2353661 |
| quartic | corner | AVX512F+VL:raw512 36892 | kd256 7173703 | flat8 2047102 |
| quartic | front | AVX512F+VL:raw1024 35926 | kd256 6184082 | flat8 1702363 |
| quartic | behind | AVX512F+VL:raw1024 35656 | kd256 6227524 | flat8 1704599 |

Raw controls include coordinate validation, not projection checks. Neither the camera contract nor its timing applies to arbitrary layouts.

Original gate: pass. Gate including reporting addendum: fail. Strict wins against all structured medians: 2/8.
