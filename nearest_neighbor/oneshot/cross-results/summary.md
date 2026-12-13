# One-shot cross-ISA: INTEL(R) XEON(R) PLATINUM 8573C; CPUs [4]; g++ (Debian 14.2.0-19) 14.2.0

First answer, wall clock, median of per-seed µs or ratios. Ratios >1 favor the indicated candidate. Best direct is independently the lowest of 12 control medians on each seed.

| N | law | best AVX2 µs | best AVX-512 µs | window512 µs | window512 × [range] | window2 × | mask3 × | min3 × | window512 wins |
|---:|:--|--:|--:|--:|--:|--:|--:|--:|--:|
| 262144 | uniform | 138.64 | 113.29 | 104.78 | 1.086 [0.924, 1.093] | 1.008 | 1.095 | 1.080 | 21/33 |
| 262144 | clustered | 137.05 | 112.13 | 103.11 | 1.092 [1.085, 1.099] | 1.022 | 1.108 | 1.091 | 23/33 |
| 262144 | skew | 160.48 | 113.35 | 104.60 | 1.077 [1.075, 1.090] | 1.014 | 1.092 | 1.076 | 23/33 |
| 1000003 | uniform | 534.92 | 410.64 | 411.07 | 1.029 [0.902, 1.064] | 0.996 | 0.929 | 1.012 | 19/33 |
| 1000003 | clustered | 796.74 | 479.36 | 429.30 | 1.054 [1.029, 1.124] | 0.969 | 1.102 | 1.097 | 15/33 |
| 1000003 | skew | 556.96 | 430.82 | 440.63 | 0.954 [0.942, 0.978] | 0.898 | 0.968 | 0.947 | 13/33 |

Same fixed window512 against fastest control for each metric:

| N | law | first CPU × | repeated wall × | repeated CPU × |
|---:|:--|--:|--:|--:|
| 262144 | uniform | 1.094 | 0.906 | 0.906 |
| 262144 | clustered | 1.094 | 0.895 | 0.895 |
| 262144 | skew | 1.077 | 0.946 | 0.946 |
| 1000003 | uniform | 1.028 | 0.960 | 0.960 |
| 1000003 | clustered | 1.052 | 1.056 | 1.057 |
| 1000003 | skew | 0.953 | 0.960 | 0.960 |
