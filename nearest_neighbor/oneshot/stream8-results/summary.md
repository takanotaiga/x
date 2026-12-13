# One-shot cross-ISA: INTEL(R) XEON(R) PLATINUM 8573C; CPUs [4]; g++ (Debian 14.2.0-19) 14.2.0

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
