# QMask: one synthetic batch campaign

1,890 calls; all 30,240 pairs of original ID and squared distance matched the exhaustive oracle. One CPU thread, five fresh trials per group. All sixteen queries were available at entry. Times include checking and any construction; no saved index.

Each ratio is the minimum control median divided by the fixed bitmap median; above one favors bitmap. A paired win requires beating all 41 on the same trial. Primary decisions use unrounded wall times. Groups 6–8 are hostile diagnostics, not scored.

## Wall

| g | Law | N | Bitmap ns | Fused × | Repeated × | kd × | Non-kd × | Fastest control × | Wins / 5 |
|--:|:--|--:|--:|--:|--:|--:|--:|:--|--:|
| 0 | uniform | 262144 | 304406 | 1.854 | 4.741 | 94.166 | 15.613 | tile4 1.854 | 5 |
| 1 | clustered | 262144 | 302611 | 1.761 | 4.801 | 90.978 | 20.937 | tile4 1.761 | 5 |
| 2 | skew | 262144 | 268312 | 2.097 | 5.496 | 101.169 | 22.787 | tile4 2.097 | 5 |
| 3 | uniform | 1000003 | 968114 | 2.261 | 6.961 | 140.914 | 25.274 | tile4 2.261 | 5 |
| 4 | clustered | 1000003 | 1483948 | 1.398 | 4.405 | 78.820 | 18.436 | tile4 1.398 | 4 |
| 5 | skew | 1000003 | 1102863 | 1.781 | 5.954 | 108.837 | 23.768 | tile4 1.781 | 4 |
| 6 | off | 262144 | 345836 | 1.970 | 4.308 | 68.316 | 15.609 | tile1 1.970 | 5 |
| 7 | ties | 262144 | 7293023 | 0.790 | 0.193 | 1.807 | 0.855 | AVX512F+VL:raw512 0.193 | 0 |
| 8 | late | 262144 | 7248254 | 0.326 | 0.206 | 2.989 | 0.747 | AVX512F+VL:stream8 0.206 | 0 |

## Thread CPU

| g | Law | N | Bitmap ns | Fused × | Repeated × | kd × | Non-kd × | Fastest control × | Wins / 5 |
|--:|:--|--:|--:|--:|--:|--:|--:|:--|--:|
| 0 | uniform | 262144 | 306936 | 1.845 | 4.708 | 93.400 | 15.494 | tile4 1.845 | 5 |
| 1 | clustered | 262144 | 304503 | 1.754 | 4.777 | 90.422 | 20.815 | tile4 1.754 | 5 |
| 2 | skew | 262144 | 269701 | 2.093 | 5.478 | 100.661 | 22.680 | tile4 2.093 | 5 |
| 3 | uniform | 1000003 | 970603 | 2.258 | 6.946 | 140.544 | 25.214 | tile4 2.258 | 5 |
| 4 | clustered | 1000003 | 1487096 | 1.397 | 4.398 | 78.656 | 18.399 | tile4 1.397 | 5 |
| 5 | skew | 1000003 | 1105518 | 1.780 | 5.899 | 108.580 | 23.591 | tile4 1.780 | 4 |
| 6 | off | 262144 | 348648 | 1.959 | 4.278 | 67.773 | 15.491 | tile1 1.959 | 5 |
| 7 | ties | 262144 | 7295740 | 0.790 | 0.194 | 1.807 | 0.855 | AVX512F+VL:raw512 0.194 | 0 |
| 8 | late | 262144 | 7250667 | 0.327 | 0.206 | 2.989 | 0.747 | AVX512F+VL:stream8 0.206 | 0 |

**Gate: PASS**. 6/6 primary wall groups reached ≥1.25×; 6/6 strictly beat the fastest control median. This does not score a single query or establish a general speedup.
