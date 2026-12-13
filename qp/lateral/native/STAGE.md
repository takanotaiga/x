# Offline stage form and equivalence gate

[The C++ stage model](lateral_stage.hpp) represents the same 120 synthetic
problems as the [pinned lateral fixture](../lateral_cases.py). It is not
an Autoware build, a new controller or another solver. No closed-loop
trajectory is generated. The reference commands, speeds, curvatures,
start error and two prior inputs are identical for all methods.

## Representation

At stage i, the scalar input is uᵢ. For i > 0, the state is lateral
error, yaw error, steering, uᵢ₋₁ and uᵢ₋₂, in that order. The two command
slots preserve the acceleration penalty without a constraint across
nonadjacent stages. At i = 0 the state is fixed: fold it into the first
dynamics bias, cost and rate bounds. Thus the 51 stage dimensions are:

| i | state | input | input boxes | mixed rows |
|---|---:|---:|---:|---:|
| 0 | 0 | 1 | 1 | 1 |
| 1–49 | 5 | 1 | 1 | 1 |
| 50 | 5 | 0 | 0 | 0 |

The matrices in each stage are column-major. The dynamics and cost are

    x⁺ = A x + B u + b
    Jᵢ = (xᵀ Q x + 2 u S x + R u²)/2 + qᵀ x + r u + offset

The first three state components follow the fixture's trapezoidal step.
For a nominal speed v, linearized yaw slope m and bias g, steering h,
yaw a and lateral displacement e, the update with Δ = 0.1 s and lag τ
is

    z  = Δ/(2τ)
    h⁺ = ((1 − z) h + 2 z u)/(1 + z)
    a⁺ = a + Δ m (h⁺ + h)/2 + Δ g
    e⁺ = e + Δ v (a⁺ + a)/2 .

The output cost of step i is on **state i+1**, including the final yaw
increment. Steering effort is a squared deviation from the feed-forward
reference, not just a quadratic on u. The jerk penalty on the interval
from uᵢ₋₁ to uᵢ uses speed vᵢ₋₁, starting at i = 1. With p and pp denoting
the previous and older command and c = 0.03 s, the three acceleration
residual forms are

    i = 0: (u₀ − 2 p + pp)/c²
    i = 1: ((u₁ − u₀)/Δ − (u₀ − p)/c)/Δ
    i ≥ 2: (uᵢ − 2 uᵢ₋₁ + uᵢ₋₂)/Δ² .

Input boxes enforce angle limits. The mixed row C x + D u is u₀ with
bounds p ± c·rate₀ at i = 0, and uᵢ − uᵢ₋₁ with bounds ±Δ·rateᵢ thereafter.
There is no state box. Some stage cost matrices are semidefinite even
though the reduced Hessian is positive definite.

## Elimination and dual signs

The backward pass keeps the terms in the remaining cost involving the
next state x:

    xᵀ W x / 2 + xᵀ (w + Σ Gⱼ uⱼ),   j > i.

Substituting A xᵢ + B uᵢ + b for that state adds Bᵀ W B to the input
diagonal, Bᵀ(w + W b) to its linear term, Bᵀ Gⱼ to each mixed input
term and bᵀ Gⱼ to the corresponding later linear term. The remaining
state terms propagate by Aᵀ. This is a fixed-state, quadratic-in-horizon
condensing pass; it is not a Riccati solve. The returned scalar is the
full zero-input trajectory cost. Add it to the usual condensed objective
if comparing with the sum of the stage costs; do not add it for the
original [audit](../lateral_audit.py).

The original signed dual vector is all 50 input-box upper multipliers
minus their lower counterparts, followed by the same differences for
the 50 mixed rows. Equality multipliers for the state transitions vanish
under state elimination: do not insert them into the signed vector.
The stage sign convention alone does not establish solver accuracy;
the actual returned u and recovered duals must pass the original audit
on the **original** P, q, A, l, u to count as a verified solve.

## Reproduce the numerical gate

Use the Python/NumPy versions in [replay.json](../replay.json), a C++17
compiler and a single BLAS thread. From this directory run:

```sh
OPENBLAS_NUM_THREADS=1 OMP_NUM_THREADS=1 MKL_NUM_THREADS=1 python3 -B stage_check.py
```

[The checker](stage_check.py) verifies the pinned generator, auditor and
input hashes. Every frame must reproduce A exactly, both bounds to
< 1e-14 absolute error and all condensed data to < 1e-10 scaled error.
The scale is 1 + |reference| for each scalar. It compares **both** the
native backward pass and an independent forward substitution of
homogeneous state coordinates to the pinned inputs. A separate 3×3
linear solve evaluates the uncondensed cost at zero and two nonzero
command probes, requiring the same scaled tolerance, including constants.
Finally, a manufactured objective with both upper and lower active faces
checks the signed-dual mapping and rejects reversed signs. The manufactured
linear terms replace q **in this sign test only**, never in timed cases.

Observed maxima over both eliminations (one host, pinned fixtures):

| Case | Frames | Absolute P | Absolute q | Absolute l,u | Scaled matrix/vector | Scaled cost |
|---|---:|---:|---:|---:|---:|---:|
| arc | 40 | 1.60e-12 | 9.10e-13 | 0 | 1.71e-14 | 2.28e-15 |
| sweep | 40 | 2.73e-11 | 5.46e-12 | 2.78e-17 | 4.34e-13 | 2.24e-15 |
| switch | 40 | 1.82e-12 | 1.37e-12 | 2.78e-17 | 2.64e-13 | 6.19e-15 |

Values rounded up. All 120 sign tests passed; A was identical throughout.
This gate checks algebra and numerical representation, not native solve
speed or quality. A pipeline comparison must charge stage packing or
condensing from the same starting data; timings taken from an already
condensed matrix answer a different question.
