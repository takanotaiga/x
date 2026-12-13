# Exact 3-D 1-NN: what the grid guarantees

For both **FacetGrid** and **certified Atlas** with fixed load, the
bounded-density model below gives **O(n) expected build and space, O(1)
expected query**. A separate **proposed** argument near the end treats
singular fourth-power skew under extra assumptions. The median-split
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
This argument alone does not cover the fourth-power skew generator,
lines, planes, narrowing clusters, empty regions of support,
sample-dependent queries or queries outside the cube.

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
result to both modes for the idealized `skew` generator. Query cost
is treated separately in the next section. Take three independent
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

## Proposed bound for singular fourth-power skew: aligned Atlas queries

**Research argument, not a claim of global novelty.** For Atlas with
refinement enabled, the proposed bound is O(1) expected query work for
the idealized independent fourth-power sites above and an independent
query from the same law, under the additional growing-lattice assumption
`n^(5/3) ≤ W ≤ n^K` for a fixed K. This does not cover arbitrary skew or
a query chosen after seeing the data.

**The main finite benchmarks do not meet this extra assumption.** With
`W = 2^26` it requires `n ≤ 49,667`. Neither 65,536 nor 262,144 sites
qualify. Their skew timings are empirical results only. A 16,384-site
smoke run clears the lower resolution threshold, but a finite run
cannot validate the asymptotic argument.

Here is a derivation. Write μ for site probability, N(J) for the sample
count in a box J, and `λ(J)=n μ(J)`. A **nominal** cell is the full
pitch cube. Its **effective** part is intersected with all ancestor cells
and the support cube; this is what counts sites. In particular, an Atlas
child does not re-fit the occupied extrema.

### Local mass facts

Up to constant factors, a coordinate interval of length d much larger
than rounding error, within O(d) of coordinate x and contained in the
support, has mass

```
(d/W) · ((x+d)/W)^(-3/4).
```

Integrate the density, treating x ≤ O(d) and x much larger than d
separately, and shift endpoints by at most seven positions for rounding.
The same expression is an upper bound up to constants for an interval
of radius d centered at x, clipped to the support. Consequences:

1. If a box T has sides comparable to s and is within O(s) of q, a
   cube centered at q of radius `v s`, v ≥ 1, has mass at most
   `O(v³ μ(T))`.
2. Inside a box with sides comparable to S, any subbox with all sides
   much larger than the rounding error has at least a constant times its
   volume fraction of the box mass. In each coordinate the minimum
   continuous density is at least one quarter of the interval average.
3. For a cube of side d between 1 and O(h) anywhere within distance
   O(v h) of q, its mass is at most
   `O(v^(9/4) (d/h)^(3/4) μ(T))` if T has side h near q. Per axis, when
   q is within O(v h) of zero, bound the small interval by O((d/W)^(1/4));
   otherwise its density is comparable to that at q. Constant shifts
   from rounding only affect constants for d ≥ 1.

### A polylogarithmic envelope for queries near singular faces

With probability at least `1-O(n^(-5))`, simultaneously for every
integer box J in the support,

```
λ(J)/2 - a log n ≤ N(J) ≤ 2 λ(J) + a log n.
```

Indeed there are at most `(W+1)^6` boxes, and binomial Chernoff bounds
and a union bound suffice for a large fixed a. Call this event H. In
particular, the lower and upper missing margins of the occupied root
box are respectively `O(1+W(log n/n)^4)` and `O(1+W log n/n)` by empty
face slabs. Off H, even the O(n log W) deterministic query bound is
negligible in expectation.

Call a directory **large** if its input count k exceeds `B log n`, for
a sufficiently large constant B depending on K, a and load. Treat the
root as splitting the support of width W. On H, every child cell of a
large directory has effective side lengths at least half its pitch s.
This is the most delicate step: thin cells would invalidate the
empty-row estimate. It is **not** an unconditional geometric property.
For example, take load 4, 48,669 copies of (0,0,0) and 16,867 copies
of (W−4,W−4,W−4) at W=2^26. The origin path has root pitch 2,581,111,
then 24-way subdivisions with pitches 107,547, 4,482, 187 and 8. The
last interval at that subdivision has only `187−23·8 = 3` effective
positions, below half a pitch. This example is outside the resolution
model. The argument below needs both H and adequate resolution.

- For parent nominal width S, its mass is at most `O((S/W)^(3/4))`.
  Since k is large, H implies `k ≤ O(n (S/W)^(3/4))`. Hence
  `s ≥ Ω(S/k^(1/3)) ≥ Ω(W k n^(-4/3))`. This also holds at the root
  where the sampled span is comparable to W.
- A subdivision into at most m(k) parts overhangs its parent upper edge
  by less than m(k) positions per axis, since
  `m(k) ceil(S/m(k)) - S < m(k)`. Origins never extend below the
  parent's lower edge. Thus any inherited upper clipping accumulates
  at most one such loss per ancestor. Along O(log W) levels the sum is
  `O(n^(1/3) log n)`. The preceding pitch bound and resolution give
  `s ≥ c B n^(1/3) log n` for a constant c independent of B. Choose
  B large enough that cumulative rounding is below s/8. The lower
  missing root margin is o(s).
- The extra root overhang or missing margin at the **upper** support
  boundary is at most `O(1+W log n/n)`. Where this can affect a cell,
  either `S ≥ W/4`, or one parent coordinate lies entirely above W/2.
  In the latter case its mass is at most `O((S/W)^(3/2))`: one regular
  and two possibly singular axes. Thus `s ≥ Ω(W n^(-2/3) k^(1/3))`
  there; in the former case `s ≥ Ω(W n^(-1/3))`. Both dominate this
  extra margin. The same estimates ensure a clamped home cell on the
  initial descent lies within O(s) of q.

Follow the home path to the first cell T containing at most `B log n`
sites, possibly empty. Its parent is large and T has pitch s. Such a
cell exists: the lower bound on s above precludes reaching unit pitch
from a large parent. H gives `λ(T)=O(log n)` for the effective box.
A nonempty T costs at most O(log² n) to traverse and supplies a witness
within O(s). If T is empty, the large parent has no contiguous run of
more than O(log n) empty x-cells on its home row: a run of r cells is
an effective rectangle of volume Ω(r s³), hence expected count Ω(r)
by local mass fact 2, the parent's expected count Ω(k), and
`s³/S³ = Ω(1/k)`. H rules out longer runs. If the whole row is empty,
the entire parent width is O(s log n). Thus the first witness is within
O(s log n); an existing smaller seed only helps.

Every visited cell of a large directory has **minimum distance** at
most `D = O(s log² n)` from q, not necessarily diameter O(D).
Before the first witness this follows from the
home path and empty-run argument. Afterwards each axis enumeration is
radius-limited, except for the unconditional home scan and the face
shortcut, which may carry over a gap in an already clamped coordinate.
A child directory covers its nominal parent and a chosen neighboring
face adds at most the incumbent radius to the gap. Even accumulating
one such increment at each of O(log W) levels gives this D.

There are only polylogarithmically many large directories to process.
For parent widths S ≥ s, group by depth and dyadic width range. At a
given depth the effective boxes are disjoint, have volume Ω(S³) and
lie within O(D+S) of q, so packing gives O((1+D/S)³) per group. For
S < s, all sites in these parents are within D+O(s) of q, a box with
only polylogarithmically many sites by fact 1, H and the bound on λ(T).
Each such site is charged at most once per depth.

Finally, for S ≥ s, fact 1 and H imply
`k = O(log n · ((D+S)/s)³)`, so child pitch is at least s divided by a
polylogarithmic factor. Only polylogarithmically many entries and
partial-axis loop iterations are needed within D. For S < s the entire
directory has polylogarithmic size. Any small subtree costs O(log² n).
This proves a uniform polylogarithmic work bound on H for in-support
queries, including the direct cache walk.

### Constant expectation

The probability q is within A h of any support face, for any fixed
sufficiently large A, is O(m^(-1/4)). The preceding envelope pays for
these queries since `m^(-1/4) polylog(n) = o(1)`. It remains to give a
uniform constant expectation for each fixed q outside these strips.

Let λ denote n times the mass of an h-cube centered at q. It is bounded
below by a positive constant but need not be bounded above. On H the
root geometry event G holds. Every root cell near q (say within 8h)
has a deterministic inner and outer box as in the build proof, with
expected counts Θ(λ). Only O(1) labels are possible. For all of those
labels, define F using **only the deterministic boxes**: some inner
count is below half its mean or some outer count exceeds twice its
mean. Unconditionally `Pr(F) ≤ C exp(-c λ)` by Chernoff bounds; there
is no independence assumption after conditioning on H or the observed
root. On H outside F, nearby counts are between fixed positive multiples
of λ. Include all outcomes in F if λ is below a fixed threshold,
enlarging C, so these counts otherwise exceed the refinement threshold.

**On H outside F**, these nearby cells each have an aligned child
directory of pitch comparable to `u = h/λ^(1/3)`. Their last cell sides
are also comparable to u: the subdivision overhang is O(n^(1/3)) while
`u ≥ Ω(h/n^(1/3))`. All nearby densities are comparable to λ/(n h³)
in the sense of box masses at these scales. The root home cell is
nonempty, so only a constant number of nearby root cells can be visited
after scanning it, regardless of any cache seed.

Apply the earlier empty-run proof **inside the root home child**, using
scale u. Let R count its empty initial x-row cells as before. The pitch
is random but lies between two fixed multiples of u, so the same
constant-size deterministic box cover works: choose y,z blocks of a
sufficiently small fixed fraction of u, and a directed x-interval
between distances `C' u` and `c' r u` for sufficiently large r. Its
mass is Ω(r/n). Hence `Pr(H, not F, R≥r) ≤ C exp(-c r)`. The first
witness bounds all visited second-level cells to distance O((r+1)u);
the whole-row case again covers the parent. The deterministic enclosing
box can be intersected with the O(h) neighborhood of q. Its expected
count is O((r+1)³), and the ordered close-pair bound at t further
halvings is O((r+1)³ 2^(-3t)). The preceding Atlas Hölder sum now
applies starting at the second level, giving O(1) expected work.

**On H and F**, use the original root row at scale h. Its tail is still
exponential in r since the law has a positive density floor at these
scales. In the enclosing box of radius O((r+1)h), fact 1 gives expected
count O(λ(r+1)³). Fact 3 gives expected ordered close-pair count at
distance at most `h 2^(-t) ≥ 1` bounded by
`O(λ² (r+1)^(21/4) 2^(-3t/4))`. Apply Hölder with exponent four to the
four factors: enclosing count, indicator of H and the row event,
indicator of a close pair, and indicator of F. Binomial fourth moments
are polynomial in λ and r; the probability factors give exponential
decay in r, t **and λ**. Root loop work is handled by the original row
tail alone. Summation over r and t is bounded independently of λ.
Combining the cases proves the stated expected O(1) result.

## Measurement

Compare query timings at several sizes with identical data, independent
queries, compiler/ISA and tie rules. Report build time, resident index
bytes, nodes, cells, logical point distances and padded SIMD lanes separately.
Check both distance and index against brute force. Include miss-heavy and
off-support queries as stress tests, not as evidence for the density model.
A timing win over the included k-d tree need not generalize to other
implementations, distributions or CPUs.
