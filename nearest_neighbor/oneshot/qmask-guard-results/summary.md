# QMask: one charged-failover campaign

3,696 calls; all 59,136 (original ID, squared distance) pairs matched the exhaustive oracle. Seven trials per group. Sixteen known queries per call. All checks, map setup and index construction are charged. One host, CPU 0.

Ratios are comparator median / failover median. Above 1 favors failover. Other42 includes dense-safe but excludes original bitmap. All43 includes both. Wins require beating every control in the specified set in the same trial. Primary groups 0–7 require three simultaneous conditions; groups 8–9 have two dense limits; groups 10–11 are diagnostics only.

## Wall

| g | Law | N | Failover ns | Bitmap × | Dense-safe × | Other42 × | Wins / 7 | All43 × | Wins / 7 |
|--:|:--|--:|--:|--:|--:|:--|--:|:--|--:|
| 0 | broad | 327683 | 417433 | 0.723 | 1.783 | tile4 1.590 | 7 | bitmap 0.723 | 2 |
| 1 | skew30 | 327683 | 332024 | 1.022 | 2.018 | dense-safe 2.018 | 6 | bitmap 1.022 | 4 |
| 2 | wideMix | 327683 | 306609 | 1.014 | 2.221 | dense-safe 2.221 | 7 | bitmap 1.014 | 5 |
| 3 | slabPatch | 327683 | 320975 | 1.031 | 1.969 | dense-safe 1.969 | 7 | bitmap 1.031 | 5 |
| 4 | broad | 1048591 | 1030946 | 1.033 | 2.373 | tile4 2.072 | 7 | bitmap 1.033 | 4 |
| 5 | skew30 | 1048591 | 1637249 | 0.694 | 1.249 | dense-safe 1.249 | 7 | bitmap 0.694 | 3 |
| 6 | wideMix | 1048591 | 1018447 | 1.005 | 1.963 | dense-safe 1.963 | 7 | bitmap 1.005 | 5 |
| 7 | slabPatch | 1048591 | 1112650 | 0.986 | 1.840 | dense-safe 1.840 | 7 | bitmap 0.986 | 3 |
| 8 | ties | 327683 | 1783417 | 7.324 | 0.989 | dense-safe 0.989 | 2 | dense-safe 0.989 | 2 |
| 9 | late | 327683 | 977454 | 9.106 | 0.941 | dense-safe 0.941 | 3 | dense-safe 0.941 | 3 |
| 10 | burst | 327683 | 611239 | 0.593 | 1.058 | dense-safe 1.058 | 6 | bitmap 0.593 | 0 |
| 11 | denseEnd | 327683 | 1416631 | 5.181 | 1.039 | dense-safe 1.039 | 6 | dense-safe 1.039 | 6 |

## Thread CPU

| g | Law | N | Failover ns | Bitmap × | Dense-safe × | Other42 × | Wins / 7 | All43 × | Wins / 7 |
|--:|:--|--:|--:|--:|--:|:--|--:|:--|--:|
| 0 | broad | 327683 | 420099 | 0.722 | 1.778 | tile4 1.585 | 7 | bitmap 0.722 | 2 |
| 1 | skew30 | 327683 | 333850 | 1.024 | 2.017 | dense-safe 2.017 | 6 | bitmap 1.024 | 4 |
| 2 | wideMix | 327683 | 308378 | 1.014 | 2.214 | dense-safe 2.214 | 7 | bitmap 1.014 | 5 |
| 3 | slabPatch | 327683 | 322827 | 1.033 | 1.965 | dense-safe 1.965 | 7 | bitmap 1.033 | 5 |
| 4 | broad | 1048591 | 1034070 | 1.032 | 2.369 | tile4 2.068 | 7 | bitmap 1.032 | 4 |
| 5 | skew30 | 1048591 | 1640267 | 0.694 | 1.249 | dense-safe 1.249 | 7 | bitmap 0.694 | 3 |
| 6 | wideMix | 1048591 | 1021289 | 1.006 | 1.961 | dense-safe 1.961 | 7 | bitmap 1.006 | 5 |
| 7 | slabPatch | 1048591 | 1115546 | 0.987 | 1.839 | dense-safe 1.839 | 7 | bitmap 0.987 | 3 |
| 8 | ties | 327683 | 1786965 | 7.312 | 0.989 | dense-safe 0.989 | 2 | dense-safe 0.989 | 2 |
| 9 | late | 327683 | 980158 | 9.083 | 0.941 | dense-safe 0.941 | 3 | dense-safe 0.941 | 3 |
| 10 | burst | 327683 | 613027 | 0.594 | 1.085 | dense-safe 1.085 | 6 | bitmap 0.594 | 0 |
| 11 | denseEnd | 327683 | 1418099 | 5.177 | 1.039 | dense-safe 1.039 | 6 | dense-safe 1.039 | 6 |

**Gate: FAIL**. 6/8 primary and 2/2 dense groups met all their requirements. See decisions.csv for the exact integer inputs. Not a single-query result.
