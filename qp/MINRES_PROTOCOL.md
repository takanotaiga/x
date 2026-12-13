# Augmented-block MINRES: frozen rejection screen

**Untimed development work counts only.** The source generator
[minres_cases.py](minres_cases.py) defines exactly six cases; no prior
confirmation set, public input, external solver, extra seed or wall-time
test. Use logical CPU 7, one numerical thread. Leave v16's header unchanged;
instrument a temporary copy of its default cold path (interval splitting
disabled). No tuning after observing results.

## Motivation, not data for this screen

The [earlier, pre-v16 trace](cold-profile.csv) spent 79–86% of wall time
in MINRES on six nonlocal cases, including setup and recovery. Its
662–1,045 steps per solve were spread across 4–5 corrections. In an
illustration only, let f=.84 of the original time be affected, the fastest
external/current ratio be .874 (a separate v16 family median), extra setup
cost .05 of original wall and per-step cost grow by 1.8×. To reach 1.5×
against that external solver requires k'/k ≤ (.874/1.5−1+f−.05)/(1.8f)
≈.247. These are **not** measured component times for the six new inputs.
Fewer arithmetic operations do not imply the same time reduction.

## Inputs and verification

Two sizes 320 and 640 per family. All q are independent unplanted draws;
the known center is for verification only. A and G have shuffled coordinates
and A has shuffled rows. P=GᵀG+I/16, m=3n/2. The first four inputs target
(i) width-three 16-variable blocks with occasional inter-block constraints,
(ii) a random rooted tree with additional chords and ancestor-spanning rows.
The final two are controls with random nonlocal five-entry constraints plus
an identical (320) or nearly dependent (640) equality pair. No expansion
property is assumed. The [previous independent verifier](affine_cases.py)
supplies rational retraction/interpolation and original-coordinate bounds;
the subclass checks the represented positive shift by exact integer Gram
identity, so no variable-box assumption is used. Repeated equalities impose
one relation; the different pair fixes an additional coordinate by subtraction.

Use requested absolute and relative 10⁻⁷. Require solved status plus
original-coordinate exact binary64 checks of primal, stationarity, normal
projection, signed complementarity and certified objective interval relative
width each ≤10⁻⁶. Neither transformed residuals nor agreement of two
implementations suffice. All six are feasible and strongly convex, hence
any reported infeasibility or recession status is wrong. For such a report
audit its returned Farkas or recession vector in exact integer arithmetic
(zero identities and strict separation in original units); no shifted or
projected witness can count. No new certificate route is introduced.

## One alternative only

On the existing scaled free-coordinate face KKT K=[H Bᵀ; B 0], attempt
M=H+BᵀB, with the current primal and dual diagonal scalings. Do not alter
the unshifted system or add regularization. Bypass coupled two-coordinate
metrics, pins, empty working sets and unsupported shapes. Rebuild for
each actual correction. Exact greedy minimum degree with deterministic
index tie-breaking; exact (no-drop) sparse LDLᵀ of the permuted M.
No incomplete or pivot-clipped substitution. Cap B outer terms at 24n,
lower factor slots including diagonal at 16n, max off-diagonal column
length 64 and sum of squared off-diagonal column lengths at 256n. A
symbolic failure is charged. Graph scratch uses at most ten 64-bit words
per variable at n≤640. Reject nonfinite values, pivots ≤2⁻²⁶ ‖M‖∞ and
a conservative triangular-absolute-sum inverse condition estimate for
‖M‖∞‖M⁻¹‖∞ above 2²⁴. No pivot shift. For M=T Tᵀ after undoing
permutations, apply the paired triangular transformations
diag(T⁻¹,I) K diag(T⁻ᵀ,I) throughout one MINRES recurrence. This is
a fixed SPD metric. The exact transformed primal block is I−CᵀC where
C=B T⁻ᵀ; its KKT eigenvalues are 1 and −sᵢ(C)², plus possible dual
zeros. Small singular values or dependencies can still defeat the method.

Keep the original projected warmup, working-set policy, per-correction
iteration ceilings and fallback policy. Metric refusal uses ordinary
MINRES. Reserve the original iteration budget across any transformed run
and its recovery, recording both. Check unscaled face residual after
lifting. A capped step can only propose a new face when finite and improving;
a breakdown, unsafe residual or failure to make progress restores the
pre-correction state and uses ordinary MINRES within remaining budget.
No approximate face result certifies the final answer.

## Counts and stop rule

Instrument both variants with a binary64 wrapper to count executed scalar
arithmetic (including divisions, elementary functions, absolute values
and floating comparisons; FMA counts twice). Count the whole solve,
including existing setup, all changed faces, verification inside the
solver, and any fallback. The modified path additionally pays a structural
surcharge for ordering scans, adjacency manipulation, edge assembly,
sorting, symbolic work, triangular indexing and state backups. This is
a conservative screening score, **not** instructions, bytes, seconds or
an exact relative-cost model. Record separately arithmetic and surcharge,
Krylov counts, every correction's disposition, active rows, factor entries,
and any refusal or failed recovery work. No estimated external result.

Reject unless **each** of the four targets (both families at both sizes)
uses the candidate with ≥4× fewer total Krylov steps and ≥2× lower total
charged work than default, and there is no lost verified solution or wrong
status on any of the six. Require both variants to certify all four targets;
a target missing ordinary MINRES is inconclusive, never a win. The
negative controls cannot offset any loss. A pass permits review only.
