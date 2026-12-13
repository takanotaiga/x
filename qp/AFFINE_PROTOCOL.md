# Proposed affine presolve development gate

**Frozen before generation or timing.** This is a protocol, not results.
Eight independent synthetic cold problems. No public or prior confirmation
data. An improvement here is evidence only for the specified structure.
All reported times, if later authorized, must include unsuccessful
admission, copies, transformations, inner solves, recovery, guards and
fallback. The solver gets P,A,q,l,u only, never the generating center,
factor, problem family, retraction, witness or held-out information.

## Fixed development inputs

| id | family | n | equalities | role |
|---:|---|---:|---|---|
|0|dense|96|affine|target|
|1|dense|192|affine|target|
|2|sparse|192|affine|target|
|3|sparse|768|affine|target|
|4|dense|96|none|no reduction|
|5|sparse|768|none|no reduction|
|6|sparse|192|unsupported|no reduction|
|7|graph|768|difference|existing graph control|

Use unsigned 64-bit SplitMix64 with wrapping arithmetic; independent state
s = 803821 + 1009·id per problem. Each draw increments s by
0x9e3779b97f4a7c15; with z=s apply in order

    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9
    z = (z ^ (z >> 27)) * 0x94d049bb133111eb
    return z ^ (z >> 31)

R(k) denotes one draw modulo k. Random permutation uses descending
Fisher–Yates, i=size−1 down through 1, swapping i with R(i+1) on each
step. Number variables from zero. The following order defines all draws;
no rejection except the distinct-index loop specified below.

1. Draw the **independent**, unplanted linear cost qᵢ=(R(2049)−1024)/512
   in index order, then the relative-interior center cᵢ=(R(1025)−512)/1024.
   No optimal x or active faces are chosen. Compute P=GᵀG+μI:
   - Dense: μ=0. G is n/4 by n, row-major (R(81)−40)/256 per entry.
     Verify the integer Gram identity and full row rank modulo 65537
     before calling it rank n/4. No substitutions or redraw if rank drops.
   - Sparse: μ=1/16. For offsets 1 then 7, and i=0,...,n−offset−1,
     append a G row w(eᵢ−eᵢ₊ₒffₛₑₜ) with w=(32+R(129))/256.
   - Graph: μ=1/16; G is diagonal, Gᵢᵢ=(64+R(129))/128.
2. Except in the no-equality inputs, use consecutive 16-coordinate blocks.
   In each block append a singleton equality at relative index 0. Then
   append pairs (1,2), (2,3), (4,5), (5,6), (7,8), (9,10), (11,12)
   in that order. For affine rows draw each coefficient in listed index
   order from [−2,−1,−1/2,1/2,1,2] via R(6). For unsupported rows use
   singleton 3 and pairs (1,−3). For difference rows use singleton 1 and
   pairs (1,−1). Set l=u=aᵀc for each. Thus each affine target removes
   exactly n/2 variables before any solver calls, if arithmetic permits.
3. Append one identity row per variable with bounds [−2,2]. Then append
   n rows as follows:
   - Dense: draw every coefficient in column order as (R(65)−32)/256.
   - Sparse: first draw three distinct column indices, consuming R(n)
     repeatedly and skipping duplicates until there are three, then in
     draw order give each a coefficient (2R(2)−1)·(64+R(129))/256,
     sign draw before magnitude.
   - Graph: draw two distinct columns by the same loop and assign (1,−1)
     in draw order. No additional coefficient draws.
   - For each row, before starting the next, choose l=aᵀc−(64+R(449))/512
     then u=aᵀc+(64+R(449))/512.
4. Permute variables then rows independently, using the draws above.
   Permutations list old indices in new order. Use sorted CSR with
   exact zeros removed. All generated model entries are dyadic and fit
   exactly in binary64. Validate the center and the Gram identity with
   integer arithmetic. Never drop a case because it was slow or difficult.

## Independent admission tests, original units

Convert each returned binary64 x,y to exact dyadic rationals. Require solved
status, finite vectors, maximum primal violation, stationarity infinity norm,
normal residual ‖Ax−clamp(Ax+y,l,u)‖∞ and maximum absolute signed
complementarity all ≤10⁻⁶. Also require an independent objective interval
of relative width ≤10⁻⁶:

- Undo the permutations. Construct a rational point w satisfying every
  equality by retaining returned values at free chain heads and isolated
  variables. Set singleton anchors to the exact generating values and solve
  the listed pairs for the second variable in sequence. Check all equations
  exactly. Interpolate w toward c by the **least** α∈[0,1] that makes every
  inequality feasible (maximum of the offending row fractions). Verify
  that h=(1−α)w+αc satisfies every original row exactly. Upper bound U=f(h).
  With no equalities start from w=x.
- Let r=Px+q+Aᵀy, bᵢ=uᵢ for yᵢ≥0 and lᵢ otherwise, and
  B=f(x)+yᵀ(Ax−b). For μ>0 use L=B−‖r‖₂²/(2μ). For the singular model
  use L=B−rᵀx−2‖r‖₁, valid because all coordinates are in [−2,2].
  Require L≤U and (U−L)/(1+max(|U|,|L|))≤10⁻⁶. No score based on the
  shifted or reduced model, optimizer agreement or a single residual.
- All eight problems are feasible and compact. Any infeasibility or
  recession claim is a status failure. Separately retain the native
  contradiction and recession fixtures. A certificate must satisfy the
  original identities, signs and strict separation exactly, with no
  residual tolerance. These fixtures never enter speed summaries.

## Proposed comparisons and stop rule

Pin one CPU and one BLAS thread. Prepare full P and A CSR before timing.
Per case and method: one worker, 2 GiB address-space cap, 10 s packet
deadline for one discarded then three measured fresh solves. Rotate method
order by three places per case. Require all three measured runs to pass.
Primary metric median end-to-end wall from full CSR conversion through
copied output and destruction, including native setup, validation, guards,
ordering, solver, restoration and all fallback work. Independent rational
checks and generation outside timers. Separate native time and route
(admission, contraction, retained rows, reject, fallback, exact status).
Record failed calls, including all timeouts, not just matched successes.
Do not rank a failed call as a win even if it returns quickly.

Use common requested 10⁻⁸ absolute and relative solver settings (affine
internally reserves its documented margin). Compare the default v16
one-shot call and the same call with cold acceleration, the separately
opted-in affine wrapper on default v16, OSQP 1.1.3 direct without polishing
at termination intervals 1,5,10,25, PIQP 0.8.1 and ProxQP 0.8.4 sparse,
and both dense controls on dense inputs. Use unchanged reference settings
and adapters from v16. Compare against the fastest eligible external and
faster eligible v16 variant separately per target. For a comparable native
one-shot call, both v16 and the wrapper must own full input copies from
the adapter; neither may reuse an initialized solver. Include the wrapper's
additional internal copies. For each no-reduction input compare against
default v16 with the same conversion and options.

Stop unless the wrapper certifies all four targets, beats fastest verified
external on ≥3/4, median per-target external/wrapper wall ≥1.5 and median
v16/wrapper ≥2, no wrong status or v16 coverage loss anywhere, and median
wrapper/default v16 wall on ids 4–6 ≤1.10. Missing eligible comparators
make the corresponding gate inconclusive, never a pass. Show id 7 separately,
even on regression. There is no authorization here for a timing run,
broader confirmation, public data evaluation or a default change.
