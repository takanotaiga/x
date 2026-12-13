# QMask: independent synthetic holdout

3,528 calls; all 56,448 pairs of original ID and squared distance matched the exhaustive oracle. One CPU thread, seven fresh trials per group. All sixteen queries were available at entry. Times include checking and any construction; no saved index.

Each ratio is the minimum control median divided by the fixed bitmap median; above one favors bitmap. A paired win requires beating all 41 on the same trial. Primary decisions use unrounded wall times. Groups 8–11 are hostile diagnostics, not scored.

## Wall

| g | Law | N | Bitmap ns | Fused × | Repeated × | kd × | Non-kd × | Fastest control × | Wins / 7 |
|--:|:--|--:|--:|--:|--:|--:|--:|:--|--:|
| 0 | broad | 393251 | 438219 | 1.958 | 5.540 | 98.361 | 15.472 | tile4 1.958 | 7 |
| 1 | skew30 | 393251 | 384947 | 2.129 | 5.917 | 103.148 | 21.815 | tile4 2.129 | 7 |
| 2 | wideMix | 393251 | 521402 | 1.629 | 4.720 | 75.536 | 17.327 | tile4 1.629 | 7 |
| 3 | slabPatch | 393251 | 459298 | 1.772 | 5.209 | 88.387 | 17.134 | tile4 1.772 | 7 |
| 4 | broad | 1310751 | 1275981 | 2.143 | 6.778 | 150.249 | 25.230 | tile4 2.143 | 7 |
| 5 | skew30 | 1310751 | 1674626 | 1.602 | 5.195 | 118.895 | 20.775 | tile4 1.602 | 7 |
| 6 | wideMix | 1310751 | 1472142 | 1.768 | 5.603 | 121.094 | 27.379 | tile4 1.768 | 7 |
| 7 | slabPatch | 1310751 | 1390826 | 1.910 | 6.219 | 134.520 | 27.153 | tile4 1.910 | 7 |
| 8 | offMix | 393251 | 499947 | 2.213 | 4.720 | 77.562 | 16.267 | tile1 2.213 | 7 |
| 9 | air | 393251 | 602455 | 2.025 | 4.098 | 78.758 | 13.544 | tile1 2.025 | 7 |
| 10 | ties | 393251 | 11325468 | 0.728 | 0.210 | 1.987 | 0.815 | AVX512F+VL:raw512 0.210 | 0 |
| 11 | late | 393251 | 10831136 | 0.233 | 0.219 | 3.520 | 0.696 | AVX512F+VL:raw1024 0.219 | 0 |

## Thread CPU

| g | Law | N | Bitmap ns | Fused × | Repeated × | kd × | Non-kd × | Fastest control × | Wins / 7 |
|--:|:--|--:|--:|--:|--:|--:|--:|:--|--:|
| 0 | broad | 393251 | 440254 | 1.955 | 5.520 | 97.914 | 15.409 | tile4 1.955 | 7 |
| 1 | skew30 | 393251 | 386581 | 2.127 | 5.898 | 102.662 | 21.731 | tile4 2.127 | 7 |
| 2 | wideMix | 393251 | 522983 | 1.629 | 4.711 | 75.314 | 17.279 | tile4 1.629 | 7 |
| 3 | slabPatch | 393251 | 460843 | 1.773 | 5.197 | 88.098 | 17.085 | tile4 1.773 | 7 |
| 4 | broad | 1310751 | 1278349 | 2.141 | 6.768 | 149.973 | 25.174 | tile4 2.141 | 7 |
| 5 | skew30 | 1310751 | 1677742 | 1.601 | 5.187 | 117.109 | 20.739 | tile4 1.601 | 7 |
| 6 | wideMix | 1310751 | 1475274 | 1.766 | 5.594 | 120.840 | 27.323 | tile4 1.766 | 7 |
| 7 | slabPatch | 1310751 | 1393876 | 1.908 | 6.207 | 134.221 | 27.096 | tile4 1.908 | 7 |
| 8 | offMix | 393251 | 501590 | 2.211 | 4.709 | 77.315 | 16.219 | tile1 2.211 | 7 |
| 9 | air | 393251 | 604914 | 2.021 | 4.086 | 78.102 | 13.494 | tile1 2.021 | 7 |
| 10 | ties | 393251 | 11328295 | 0.728 | 0.210 | 1.987 | 0.815 | AVX512F+VL:raw512 0.210 | 0 |
| 11 | late | 393251 | 10833865 | 0.233 | 0.220 | 3.520 | 0.696 | AVX512F+VL:raw1024 0.220 | 0 |

**Gate: PASS**. 8/8 primary wall groups reached ≥1.25× AND ≥5/7 paired wins. 8/8 reached ≥5/7; 8/8 strictly beat the fastest control median. This does not score a single query or establish a general speedup.
