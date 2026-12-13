# How many full distances does the one-shot SIMD screen compute?

This is a bound on one part of the work in [the raw AoS scan](README.md),
**not** on the total number of operations. Every input tuple is inspected,
and the total worst-case work is Θ(n). No previous index is available.

Consider independent identically distributed sites and an independent query
in the support. Let W be the lattice width on each axis and hold the SIMD
width, group size and prefix length constant. The number of complete
3-D squared distances evaluated by the stripe kernel has expectation

- **O(log(n+1) + n/W³)** for site masses bounded between `c/W³` and
  `C/W³` on the cube, with fixed `0<c≤C`. This includes uniform data and
  the [fixed-width cluster mixture](../ANALYSIS.md) with 5% uniform
  background, conditional on its centers.
- **O(log(n+1) + n/W^(3/2))** for the discrete fourth-power generator,
  with an independent query from the same law. No lower bound on W as a
  function of n is required for this count. It is separate from the
  [conditional analysis of indexed Atlas queries](../ANALYSIS.md).

These orders are mathematical models for the random laws, not assumptions
that a fixed pseudorandom run is independent in a formal sense. The
constants can be large. Duplicates, adversarial order or a query selected
in response to the sites can change the workload.

## Record-minimum argument

Fix the query q. Let μ be the site distribution, r the exact Euclidean
distance to the best of t already processed sites, B(q,r) the **open**
Euclidean ball, and C(q,r) the **closed** max-norm cube. The current
integer radius admits no site outside C(q,r). For positive r, the two
models below satisfy, for a constant K,

```
μ(C(q,r)) ≤ K μ(B(q,r)).
```

One stripe consists of G sites, one from each of G folded blocks. A
surviving stripe has some x, some y and some z coordinate inside the
respective closed intervals. They need not come from the same site. Take
the union over at most G³ assignments of source sites to axes. For a
product distribution each individual assignment has probability
μ(C(q,r)), because even coordinates taken from the same site are
independent. For the bounded-mass model, a k-axis projection has per-tuple
mass at most `C/W^k`, by summing over the unused axes. Multiplying over
the distinct source sites gives probability at most `C³/c` times
μ(C(q,r)) for each assignment. Independence applies conditional on the
processed prefix and q; we use no independence between stripe events.

A surviving stripe entails at most G exact distances. The full group has
a fixed number of stripes. The expected count of complete distances from
a group, counting only cases r>0, is therefore bounded by a constant
times the expectation of μ(B(q,r)). This last expectation is exactly
the probability that a fresh independent site is **strictly** closer
than all t previous ones, at most 1/(t+1) by exchangeability. Ties do not
spoil the argument: the fresh site must be the unique strict minimum.

At r=0 the open ball is empty, but C(q,0) has mass μ({q}). Hence the
same calculation adds at most a constant times μ({q}) per group. Summing
over prefixes whose lengths grow in fixed increments, and adding the
constant seed and tail, gives

```
E[full distances | q] = O(log(n+1) + n μ({q})).
```

For a bounded-mass cube, the open ball contains a subcube directed into
the support of side comparable to r when r is at least a fixed constant
and at most the cube diameter. At smaller positive radii it contains q,
and the closed cube has a bounded number of lattice points. These volume
and mass bounds prove the required comparison and the first claim.

## The discrete quartic law

On one axis let U be uniform on `{0,...,W−1}`, Y = ⌊U²/W⌋ and X = ⌊Y²/W⌋.
Translations do not matter. Write p(j)=Pr(X=j). Couple U to ⌊WT⌋ with T
uniform on [0,1). The map `x ↦ x²/W` is 2-Lipschitz on [0,W]. Including
all three floors, X differs from WT⁴ by at most seven positions. The
continuous variable has density `1/(4 W^(1/4) x^(3/4))` for 0<x<W.

For 16≤d≤W, the mass within d of j is comparable, with fixed factors, to

```
d W^(-1/4) (j+d)^(-3/4).
```

For the lower bound shrink the interval by seven on both ends and clip
to [0,W]; its length is at least d−7 and the minimum density suffices.
For the upper bound enlarge by seven. If j≥4d the density throughout
is comparable to that at j+d; otherwise integrate from zero to at most
6d. In particular, for r≥64 up to the cube diameter, use the product of
three intervals of radius `r/(2√3)` inside B(q,r), and compare to the
intervals of radius min(r,W) defining C(q,r). Their radii have bounded
ratio. This proves the comparison at large scales.

At small scales the integer support can contain gaps. For a **supported**
j the point mass is comparable to

```
W^(-1/4) (j+1)^(-3/4).
```

Indeed the upper estimate, even for the mass of all sites within 64 of
j, follows by enlarging by seven and using the same density argument.
For a lower estimate:

- If j+1 ≥ W/256, any supported j has probability at least 1/W, which
  suffices up to a constant.
- Otherwise the possible integers Y lie in
  `[√(jW), √((j+1)W))`, of length at least `√(W/(j+1))/2 > 8`.
  For each such y, valid integers U lie in
  `[√(yW), √((y+1)W))`, of length at least `√(W/(y+1))/2`.
  Here `y+1 ≤ (17/16)√((j+1)W) ≤ 17W/256`, so this second length exceeds
  one and is Ω((W/(j+1))^(1/4)). Each half-open interval of length at
  least one contains at least half its length in integers. Combining the
  two counts and dividing by W proves the point-mass lower estimate.

For 0<r<64 the open ball includes q, and the closed cube mass is at
most a constant times μ({q}) by the three one-axis estimates. This
finishes the comparison. Finally, drawing q from the same product law,

```
E[μ({q})] = (Σ_j p(j)²)³
          ≤ O(W^(-1/2) Σ_{j≥0} (j+1)^(-3/2))³
          = O(W^(-3/2)).
```

This proves the second count. It does not imply a sublinear scan, faster
first answers on every CPU, or a new asymptotic record against all known
methods.
