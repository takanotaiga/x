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

## Optional candidate caches and measurement

A fixed work and storage budget **per cell** for building a candidate cache
preserves the build and space bounds. A constant-cost lookup that either
certifies an answer or falls back to the same uncached query preserves the
query bound. An unbounded neighborhood scan during construction or a
different fallback requires its own analysis.

One safe exclusion test over an integer query box uses a witness w and a
candidate p. The difference `||q-p||² - ||q-w||²` is affine in q. Its
minimum uses the upper endpoint on axes where `p_i > w_i` and the lower
endpoint otherwise. A positive minimum excludes p; zero permits exclusion
only if w wins the index tie. Merely listing winners at the corners is
insufficient: a site may win only in the interior. For related prior work
on voxel candidate lists see [Drost & Ilic (2018)](https://link.springer.com/article/10.1007/s00138-017-0889-4).

Compare query timings at several sizes with identical data, independent
queries, compiler/ISA and tie rules. Report build time, resident index
bytes, nodes, cells, logical point distances and padded SIMD lanes separately.
Check both distance and index against brute force. Include miss-heavy and
off-support queries as stress tests, not as evidence for the density model.
A timing win over the included k-d tree need not generalize to other
implementations, distributions or CPUs.
