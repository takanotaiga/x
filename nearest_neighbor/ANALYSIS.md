# Exact 3-D 1-NN: what the grid guarantees

For the **uncached FacetGrid traversal** with fixed load, the model below gives
**O(n) expected build and space, O(1) expected query**. The median-split
`SimdKdTree` must descend Ω(log n) nodes for a fixed leaf size, even with SIMD
leaves. This is a difference in traversal cost, not necessarily in the number
of point distances. It is **not** a new asymptotic record for exact 1-NN:
[Bentley, Weide & Yao (1980), Theorem 3](https://people.sc.fsu.edu/~jburkardt/classes/reu_2001/nearest_neighbor/p563-bentley.pdf#page=12)
already give constant expected search by cells for a uniform hypercube in
fixed dimension. Returning one result takes Ω(1) word operations.

## Exactness is distribution-free

The contract is a static set of signed 30-bit integer triples, with the
lexicographically smallest `(squared Euclidean distance, original input index)`
as answer. It is not an exactness claim for arbitrary real data rounded to
this format. Each coordinate difference fits in a signed 32-bit lane and
the sum is at most `3(2^30 - 1)^2 < 2^62`. The scalar and SIMD paths use
wide products and sums. Padding with an already present site cannot improve
the result. At unit pitch, retaining the least index of coincident sites
preserves the answer.

- Every site has one home cell per directory. A child directory contains just
  the sites assigned to that cell. Extending the last cell past the data's
  bounding box can only make its distance lower bound more conservative.
- For pitch `s`, an inclusive coordinate interval is `[a, a+s-1]`. Its squared
  gap to `q` is `max(0, a-q, q-(a+s-1))²`. Gaps add over axes. Starting at
  the clamped home interval, the gap is nondecreasing in either direction.
  Thus the nested z, y, x loops can stop on a side when the partial sum
  **exceeds**, not equals, the best squared distance. The best distance
  cannot increase. An outside query has no further cells on the clamped
  outer side.
- If the radius after the home scan is at most `floor(s/2)`, a query inside
  its interval has gaps to the neighboring intervals summing to `s+1`.
  At most one can qualify. For an exterior clamped coordinate, any further
  inward cell is already too far. The seven nonempty combinations of the
  possible faces therefore suffice, including edges and the corner.
- These arguments apply recursively with the current incumbent. Equal
  distances must still be considered for the smaller index. The k-d tree
  likewise permits equality when testing a far subtree.

## Deterministic bounds and counterexamples

A directory over `k` sites has at most `m(k)^3 = O(k)` cells, where
`m(k) = max(2, ceil((k/load)^(1/3)))`. With widest inclusive span `S`,
its pitch is `ceil(S/m(k))`. Counting and scattering take linear work.
A recursive child spans at most `ceil(S/2)` and contains strictly fewer
sites: the two extremes of the widest dimension occupy different cells
whenever `S > 1`. Children at a given depth partition a subset of the sites.

Writing `W` for the width of a containing cube in integer positions, the
depth `L` is at most `min(n, 1+ceil(log2 W))` for nonempty input. Construction
(including amortized vector growth), space and even a full traversal cost
O(n L) each. In particular a subtree of `k` sites costs at most O(k²)
independently of coordinate width. This loose bound will suffice below.

There is no universal sublinear query guarantee. Put the sites at the eight
corners of a large cube with repetitions and query its center. Even the
true nearest radius leaves Θ(n) root cells strictly inside the empty ball
when the pitch is small relative to the cube. The uncached grid cannot
prune those cells by distance. Conversely, a median tree with equal
split coordinates and all sites coincident with the query can visit every
leaf to resolve ties. Its fixed-bucket near descent costs Θ(log n) for
large n, worst query O(n), storage O(n), and build O(n log n) with
average-linear median selection. The [classical expected logarithmic
analysis](https://doi.org/10.1145/355744.355745) is not a worst-case bound.

## Expected cost, including the data-dependent origin

Use a word-RAM family with enough bits for addresses, differences and squared
distances, and constant-time word arithmetic and cell indexing. The binary
has finite coordinate, count and directory limits; the asymptotics concern
the same geometric algorithm with sufficient word widths, not unlimited
inputs to one executable.

For fixed load, take n independent identically distributed sites on a cube
of W integer positions per axis. Each lattice triple has probability between
`c/W³` and `C/W³` for fixed `0 < c ≤ 1 ≤ C`. Let `m = m(n)`, `h = W/m`,
and assume `W ≥ 8m²` to simplify integer rounding. Fix any query in that cube
independently of the sites. Constants can depend strongly on c, C and load.

Uniform data satisfy this model. So does the idealized clustered generator
conditional on its centers: the fixed uniform background gives the lower
bound; each cluster has fixed fractional width, and conditioning on five
of the six noise summands leaves O(1/W) mass per coordinate value.
The conclusion need not extend to the fourth-power skew generator, lines,
planes, narrowing clusters, empty regions of support, sample-dependent
queries or queries outside the cube.

### Build and space

The root pitch never exceeds `h+1`. Two sites in one root cell must be
within `h+1` in every coordinate. Conditional on the first site, the
probability of this proximity is O(1/m³) = O(1/n), regardless of the
sample-dependent grid boundaries. If `k_j` is root cell j's occupancy,
counting ordered pairs and the diagonal gives `E[Σ k_j²] = O(n)`.
This pays for every child subtree by the deterministic bound, in addition
to the linear root. No assumption on conditional independence within cells
is needed.

### Query

1. **Control the root geometry.** Let G be the event that each of the
   six cube faces has a sample within `h/8` coordinate units of it.
   Each corresponding fixed slab has probability Ω(1/m), so
   `Pr(not G) ≤ 6 exp(-Ω(n/m))`. Even O(n²) work there contributes O(1)
   in expectation. On G, every occupied-axis span is at least `W-h/4`.
   Each axis has m cells: after the first m−1, at least
   `W-h/4-(m-1)(h+1) ≥ 5h/8` positions remain. Thus even clipped cell
   sides have length between `5h/8` and `h+1`. The clamped home intervals
   are within `2h` of the query.

2. **Bound the first empty run.** Until the first site is found, the
   root visits the home x-row in order: home, decreasing x, increasing x.
   On G let R count the initial empty cells, taking R=m if the whole row
   is empty. There are constants A, a > 0 such that
   `Pr(G and R ≥ r) ≤ A exp(-a r)`.
   To see this without conditioning the samples on G, take `64 ≤ r ≤ m`.
   At least one side has a consecutive empty run of at least `(r-1)/2`
   cells beyond home. Along that direction the run covers the integer
   positions from distance `3h` through `rh/8` from the query (round inward).
   In y and z the home intervals each contain a full block of
   `floor(h/8)` consecutive integers from a fixed partition anchored at
   the query. Only a constant number of such blocks are within `2h`.
   Hence one of a constant number of **sample-independent** boxes of
   volume Ω(r h³) must be empty. Ignore boxes not contained in the cube.
   Each remaining box has probability mass Ω(r/m³); independence and a
   union bound prove the tail. Enlarge A for smaller r.

3. **Pay for the remaining work.** If R=r<m, the first nonempty root
   cell supplies a site at distance O((r+1)h), even if that cell uses a
   child grid. The radius thereafter only shrinks. If r=m the same scale
   covers the whole cube. Thus O((r+1)³) root operations suffice, counting
   the partial-axis loops and their failed boundary checks. Every site in
   any visited root cell lies in a deterministic box centered at the query
   with half-width `B(r+1)h` for a fixed sufficiently large B.
   Let `K_r` count **all** sites in this box. Unconditionally it is binomial
   with mean O((r+1)³), so `E[K_r⁴] = O((r+1)^12)` by factorial moments.
   Descendant work is O(K_r²). By Cauchy–Schwarz,
   `E[1_{G and R=r} K_r²] ≤ sqrt(Pr(G and R≥r) E[K_r⁴])`.
   Summing this and the root cost over r gives a convergent polynomial
   times exponential series. Thus expected query work is O(1), including
   recursion. This does not require R and local density to be independent.

## Certified Atlas: full parent cells instead of data bounds

In this mode the root is unchanged, but each child directory covers the
whole parent cell rather than fitting the occupied bounds. Its last cells
may be conservative extensions. The pitch still at least halves after
subtracting one: `ceil(s/2)-1 ≤ (s-1)/2`. The number of sites need **not**
decrease, so do **not** use the preceding O(k²) shortcut. The O(n L)
deterministic bounds still hold with `L ≤ 1+ceil(log2 W)`, without the
minimum with n.

### Why the certificate is exact

For each terminal box Q, consider the squared distance from a site to
the **box**, a lower bound valid for every query in Q. Starting at the
root, collection includes all sites in the box expanded by integer radius
b in each coordinate, even across directory levels. Sites outside have
squared lower bound at least `b²+1`. The pool starts with this cutoff.
Truncating a pool lowers the cutoff to at most the first excluded lower
bound; any later rejected site meets the current cutoff or exceeds it.
The cutoff only decreases. A collection over budget installs **no**
certificate.

Inside the retained pool, the difference `||q-p||² - ||q-w||²` for a
candidate p and a witness w is affine in q. Its minimum over Q uses the
upper endpoint where `p_i > w_i` and the lower endpoint otherwise. A
**strictly positive** minimum excludes p everywhere, even if the witness
is itself later excluded by another witness. Strict improvements cannot
cycle. Merely listing winners at the corners is insufficient: a site can
win only in the interior. See [Drost & Ilic (2018)](https://link.springer.com/article/10.1007/s00138-017-0889-4)
for related prior work on voxel candidate lists.

The direct walk must locate a box actually containing q. A cached winner
is conclusive only when its squared distance is **strictly less** than
the cutoff. Equality could hide a better index. On a miss the complete
aligned-grid traversal runs, optionally seeded with a real site's distance
and ID. A fixed collection budget, fixed pool and fixed witness limit
bound the extra construction work and space per directory entry. Batching
interleaves independent walks; it does not change the certificate.

### Expected costs without strict occupancy decrease

Use the bounded-density assumptions above. Number the root cells as
level t=0. At level t, a cell can spawn a child only if its pitch exceeds
one and at least two sites share it. Any two such sites differ by at most
`D_t = h 2^(-t)` on every axis. If `D_t < 1` there are no children. For
larger D_t the probability that an ordered pair is this close is at most
`O((D_t/W)³) = O(2^(-3t)/n)`. This argument requires neither a fixed
alignment nor independence of points after partitioning.

The work and storage for child directories at level t+1 are O(1) per
participating site. Charge each site to a different ordered pair with it
as first member. The expected charge is O(n 2^(-3t)), summable over t.
This proves O(n) expected construction and storage, including compilation
of the cache.

For queries, define R from the initial home row **as if no cache existed**.
The same root-work and localization bounds apply. A seeded radius either
already fits the O((r+1)h) bound, or cannot prune any of the initial r
empty cells or the first nonempty cell before obtaining that bound. A
direct probe descends only from the root home cell, or misses. Thus
both the probe and fallback are covered by the same enlarged deterministic
box counted by K_r.

Let P(r,t) be the event that two sites in this box are within D_t in max
norm. Its probability is at most `O((r+1)³ 2^(-3t))`: sum over ordered
pairs, requiring the first site to be in the box and the second near the
first. On G and R=r, work at level t+1 is O(K_r) and vanishes unless
P(r,t) occurs. Hölder's inequality bounds its expected contribution by
a constant times

```
(E[K_r²])^(1/2) · Pr(G and R=r)^(1/4) · Pr(P(r,t))^(1/4).
```

This is summable in both r and t by the exponential row tail and binomial
moments above. On the bad event outside G, level t+1 costs O(n) only
when some close pair exists anywhere. Bound the joint probability by
`sqrt(Pr(not G) · O(n 2^(-3t)))` and sum over t. Even including the root,
this contributes O(1). Hence the **certified mode also takes O(1) expected
query work**, without assuming any minimum certificate hit rate.

## Singular fourth-power skew: build and space only

The following extends the **O(n) expected construction and storage**
result to both modes for the idealized `skew` generator. It does **not**
establish constant expected queries there. Take three independent
coordinates generated as in the benchmark: uniform integers in `[0,W)`,
squared, divided by W and floored twice. The resulting coordinate is
within seven positions of `W U⁴` for a coupled continuous uniform U
(four from initial rounding and three from the two floors). Thus the probability of any interval of length
`d ≥ 1` is O((d/W)^(1/4)). On intervals away from zero use the density
`(x/W)^(-3/4)/(4W)` of the continuous coordinate, enlarging or shrinking
endpoints by that fixed rounding error.

The six face slabs still have mass Ω(1/m), so G holds except with
exponentially small probability in n/m. For each site, conditional on
its position, the probability it participates in any child at level t+1
is at most `min(1, O(n (D_t/W)^(3/4)))` by a union bound over neighbors.
Summing over t gives O(log(n+1)) expected levels uniformly in position.
The bad event outside G is negligible: use the same geometric-mean
bound as above with global pair probability
`O(n² (D_t/W)^(3/4))`.

On G the root cell with axis label j has endpoints within `h/4+1` of
`jh` and `(j+1)h` in that coordinate, by the pitch and origin bounds.
Cells touching label zero in any coordinate lie in fixed boundary strips
of total mass O(m^(-1/4)). Their site charges are therefore at most
`O(n m^(-1/4) log(n+1)) = O(n)` in expectation.

For the other cells fix a label triple. Its nominal cube has side h;
define λ as n times its continuous probability. Use deterministic inner
and outer boxes obtained by moving every face inward or outward by h/3.
For sufficiently large n they sandwich the actual cell on G. Within the
outer box the continuous density varies by at most a constant factor,
since every label is at least one. The inner and outer expected counts
are Θ(λ). A cube of half-width `1 ≤ d ≤ 2h` intersected with the outer
box has probability at most `O((λ/n)(d/h)³)`, including rounding.

- If the root cell has at least a small fixed multiple of λ sites, its
  child pitch minus one is at most `O(h/λ^(1/3))`. At each subsequent
  level this upper bound halves. For level t steps after that subdivision,
  the expected number of ordered close pairs in the outer box is at most
  `O(λ² (2^(-t)/λ^(1/3))³) = O(λ 2^(-3t))`. This pays for descendants;
  the first child itself costs O(λ) in expectation by the outer count.
- Otherwise the inner binomial count is small, an event of probability
  at most `exp(-Ω(λ))` by a lower-tail bound. At root-relative level t
  the charge on this event is bounded both by `O(λ exp(-Ω(λ)))` in
  expectation (too few sites) and by `O(λ² 2^(-3t))` (ordered pairs in
  the outer box). Their geometric mean is O(λ 2^(-3t/2)), summable.

The nominal cubes are disjoint, so their λ values sum to at most n.
The boundary, interior and exceptional cases together prove the claim.

## Measurement

Compare query timings at several sizes with identical data, independent
queries, compiler/ISA and tie rules. Report build time, resident index
bytes, nodes, cells, logical point distances and padded SIMD lanes separately.
Check both distance and index against brute force. Include miss-heavy and
off-support queries as stress tests, not as evidence for the density model.
A timing win over the included k-d tree need not generalize to other
implementations, distributions or CPUs.
