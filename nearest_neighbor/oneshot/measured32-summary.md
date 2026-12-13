Ratios >1 favor the fixed candidate; contracts are scored separately.
Seven first answers per group. Wins are counts out of seven.

| Family | Seed | Contract | Candidate | Median µs | Best direct | Direct × | Closest other | All × | Ablations × | Wins direct/all |
|:--|--:|:--|:--|--:|:--|--:|:--|--:|:--|--:|
| heldout | 482137 | checked | gate | 163.78 | cube2048 | 1.004 | cube2048 | 1.004 | gate0 1.369, gate2048 1.173 | 0/0 |
| heldout | 482137 | trusted | rivet | 82.77 | adaptive | 1.319 | fixed | 0.992 | fixed 0.992, branched 1.104 | 6/1 |
| heldout | 625871 | checked | gate | 193.73 | cube512 | 0.835 | cube512 | 0.835 | gate0 0.925, gate2048 1.120 | 1/1 |
| heldout | 625871 | trusted | rivet | 80.92 | two | 1.297 | branched | 1.043 | fixed 1.046, branched 1.043 | 7/4 |
| heldout | 906023 | checked | gate | 182.14 | simd512 | 0.948 | gate2048 | 0.925 | gate0 1.161, gate2048 0.925 | 1/1 |
| heldout | 906023 | trusted | rivet | 93.62 | slab2048 | 1.161 | fixed | 0.884 | fixed 0.884, branched 0.955 | 5/4 |
| box | 482137 | checked | gate | 225.92 | simd512 | 0.797 | simd512 | 0.797 | gate0 1.150, gate2048 1.124 | 1/1 |
| box | 482137 | trusted | rivet | 166.41 | simd2048 | 1.011 | simd2048 | 1.011 | fixed 1.271, branched 1.303 | 2/2 |
| box | 625871 | checked | gate | 230.41 | simd2048 | 0.862 | simd2048 | 0.862 | gate0 0.951, gate2048 0.864 | 0/0 |
| box | 625871 | trusted | rivet | 255.21 | simd2048 | 0.643 | simd2048 | 0.643 | fixed 1.539, branched 1.288 | 1/1 |
| box | 906023 | checked | gate | 186.04 | simd512 | 1.002 | simd512 | 1.002 | gate0 1.213, gate2048 1.251 | 2/2 |
| box | 906023 | trusted | rivet | 124.53 | adaptive | 1.178 | adaptive | 1.178 | fixed 1.808, branched 1.293 | 4/3 |
| exterior | 482137 | checked | gate | 350.55 | simd2048 | 0.486 | simd2048 | 0.486 | gate0 0.928, gate2048 0.863 | 0/0 |
| exterior | 482137 | trusted | rivet | 501.36 | simd512 | 0.308 | simd512 | 0.308 | fixed 1.016, branched 0.993 | 0/0 |
| exterior | 625871 | checked | gate | 283.81 | simd2048 | 0.578 | simd2048 | 0.578 | gate0 1.161, gate2048 1.010 | 0/0 |
| exterior | 625871 | trusted | rivet | 255.24 | simd512 | 0.594 | simd512 | 0.594 | fixed 1.155, branched 1.677 | 1/1 |
| exterior | 906023 | checked | gate | 236.66 | simd2048 | 0.694 | simd2048 | 0.694 | gate0 1.293, gate2048 0.969 | 0/0 |
| exterior | 906023 | trusted | rivet | 178.85 | simd2048 | 0.790 | simd2048 | 0.790 | fixed 3.210, branched 1.262 | 1/1 |
