# Why changing the direct factor alone is not the next broad experiment

Design note only. No new run, implementation, public input or change to
solver defaults. These are limits for a *specified partition of work*,
not lower bounds on QP solving or forecasts for another problem set.

## Existing development trace, **before v16**

[Recorded profile](cold-profile.csv) · [timer boundaries](cold_trace.py) ·
[v16 branch changes and caveats](V16.md). The [profile driver](cold_profile.py)
used v15 with an instrumented copy; these are **not** v16 factor fractions.
For each CSV row divide the sum of `sparse_factor_us`, `sparse_tri_us`,
`dense_factor_us`, `dense_forward_us` and `dense_back_us` by `wall_us`.
Those separate leaf-level paths are the only ones counted here.
`Profile::build` also includes allocation and symbolic work, so a numeric
kernel cannot reclaim its entire measured time. Do not add the nested
`symbolic_us`, `general_us`, `condensed_us` or `interior_us` timers.

| Family | Dimensions in order | Fraction in these direct routines |
|---|---|---|
| local | 128, 384, 768 | 18.8%, 22.1%, 22.1% |
| long | 128, 384, 768 | 43.2%, 0%, 0% |
| random | 128, 384, 768 | 74.1%, 0%, 0% |
| shuffled | 128, 384, 768 | 50.6%, 0%, 0% |
| dense_spd | 64, 128, 224 | 14.4%, 14.6%, 8.9% |
| dense_psd | 64, 128, 224 | 18.9%, 15.4%, 80.8% |

Even deleting all of these calls, with everything else unchanged, would
give at most about 1.29× internally for local and 1.18× for dense SPD.
Dense PSD at 224 is a counterexample to a blanket dismissal. But the
optional v16 interval path already changes it to a one-factor map. In a
dense step, two triangular passes cost about 2n² floating operations and
the two rectangular products about 4mn, before history and projection.
These counts do **not** measure time. Single-RHS triangular dependencies
and data movement can dominate arithmetic. The earlier percentages must
not be applied to that new map.

The six zero entries had no direct factor call. Instead `minres_us/wall_us`
was 84.2%, 85.9% (long), 78.9%, 82.3% (random), and 81.6%, 86.4%
(shuffled). This includes preparing and recovering each correction. The
recorded 662–1,045 Krylov steps are **sums over four or five corrections**,
not one slow linear solve. Some of these groups now use the optional
v16 path. The old trace cannot establish current per-branch shares.

## How large a kernel improvement would matter?

Let r = fastest verified external time / current wall time, f the share
a kernel could affect, and k its own speed factor. Holding everything else
fixed, the new ratio would be r / (1−f+f/k). For a 1.5× target the required
share is at least (1−r/1.5)/(1−1/k). Applying this formula to a **different**
experiment, the [affine development table](affine-results.csv), does not
assume those problems share the earlier timing fractions.

| Affine target | r | Required f even with free kernel | Required f at k=4 |
|---|---:|---:|---:|
| Dense 96 | 0.3654 | 75.6% | 100.9% (impossible) |
| Dense 192 | 1.0034 | 33.1% | 44.1% |
| Sparse 192 | 0.9288 | 38.1% | 50.8% |
| Sparse 768 | 0.4696 | 68.7% | 91.6% |

[All four targets contracted without fallback](AFFINE_GATE.md), but
their native timer combines transformation, solves and recovery. It
cannot show whether any one component meets those thresholds. Exact
supernodes could help some fill patterns; a faster dense panel could
help some repeated dense factors. Neither changes a matrix-free
correction. These measurements do not justify a broad direct-kernel
rewrite or a universal conclusion about achievable speed.
