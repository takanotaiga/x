# JointRing: first answer on a *producer-guaranteed* pinhole image

This is **not** the arbitrary raw AoS problem. On unrestricted data,
changing an uninspected site can change the exact answer. Here an
external camera model and row-major raster positions constrain even
uninspected sites. If the application has to sort a cloud, fit a camera
or audit the coordinates first, that work is not free. Do not apply
this interface to an unordered scan or a generic LiDAR return stream.

Prior art: [PCL OrganizedNeighbor](https://pointclouds.org/documentation/classpcl_1_1search_1_1_organized_neighbor.html)
already searches projectable organized clouds, including those from
stereo and time-of-flight cameras. Its [implementation](https://pointclouds.org/documentation/organized_8hpp_source.html)
expands a pixel search box and updates projected-radius bounds. The
comparison below uses a from-scratch integer analogue with independently
stoppable strips, **not** an installed PCL binary. The specific experiment
is whether a **joint two-plane integer certificate** removes additional
strips beyond that strong projection-only baseline. No priority claim.

## Contract and use

```cpp
#include "organized.hpp"
using namespace xnn::organized;
Camera camera{320,240,280,160,120,140,4096,8192};
Counts work;
// points is a complete vector of 12-byte xnn::Point records.
// q is an independent xnn::Point in the same camera frame.
auto a = nearest_checked(points, q, camera, &work);
// For a caller that already guarantees this model at production:
auto b = nearest_trusted<Rule::joint>(points, q, camera);
```

* Signed 30-bit coordinates carried in int32, exact squared Euclidean
  distance, smallest row-major source ID on ties. Reject out-of-range
  queries, invalid metadata and incorrect frame size in **both** APIs.
  Width/height each 1…8,192; common focal length f in 1…16,384;
  integer principal point (cx,cy) inside the raster; integer tolerance
  ε in 0…2³⁰; calibrated near and far depths 1 ≤ near ≤ far ≤ 2²⁹−1.
* For pixel (u,v), the original producer guarantees either a hole
  represented by exactly (0,0,0) or a valid (X,Y,Z) satisfying

      near ≤ Z ≤ far
      |f X − (u−cx) Z| ≤ ε
      |f Y − (v−cy) Z| ≤ ε.

  For example, multiplying measured depth by its calibrated ray and
  rounding X and Y to the nearest integer allows ε = ⌈f/2⌉. The model
  allows a **known** larger bound for calibration/rounding error. A
  plausible estimate is not a guarantee. Near/far are fixed sensor
  limits, not inferred per-frame extrema. No missing-record compaction.
* `nearest_checked` first performs a full Θ(N) pointwise `audit`,
  including every hole. `nearest_trusted` does not. A malicious or
  mistaken producer can conceal the actual winner; no certificate
  applies to a lying frame. Return the normal sentinel if all pixels
  are absent. No search index, coordinate copy, per-pixel mask or
  prior-query state. GCC/Clang signed 128-bit integer support required.

## Algorithm and exactness

Let s = clamp(qz, near, far), q′ = (qx,qy,s). Seed the search at
the nearest rounded, clipped projection of q′. Expand the rectangle
one pixel at a time on each side. Before expanding, test the **entire
remaining strip on that side**, including its unvisited corners. If
impossible, retire that side permanently; otherwise scan the new edge.
At a corner the second edge sees the first edge's updated bounds.
No pixel is repeated by this traversal. An uncertified side eventually
reaches the frame boundary, even if the seed and all other pixels
are holes.

For incumbent squared distance B, set D = B − (qz−s)². For every
valid p, (Z−s)(s−qz) ≥ 0, so a winner or tie satisfies

    ||q′ − p||² ≤ D.

A rectangular set of pixel columns has offsets a…b relative to cx.
Since Z is positive, it satisfies the two halfspaces

    −f X + a Z ≤ ε,      f X − b Z ≤ ε.

Rows give analogous constraints on Y. At q′, at most one constraint
per axis is violated. For an active face with outward normal n and
excess V = n·q′ − ε > 0, all possible competitors obey
n·(q′−p) ≥ V. Cauchy–Schwarz excludes the rectangle if V² > D ||n||².
This is the single-plane comparator.

**Joint test.** If both axes violate a face, take normals n₁,n₂ and
excesses V₁,V₂. Write A = n₁·n₁, B₂ = n₂·n₂, C = n₁·n₂,
Δ = A B₂ − C² > 0. The normals are independent because their
nonzero transverse components are on separate axes. Set

    m = B₂ V₁ − C V₂,     n = A V₂ − C V₁,     L = m V₁ + n V₂.

If both weights are positive, w = m n₁ + n n₂ satisfies
w·(q′−p) ≥ L and ||w||² = Δ L. It follows that **L > D Δ**
excludes the rectangle. Otherwise use only the separate safe tests.
No division or approximate square root. All exclusion tests are strict:
ties survive. A certified region stays excluded as the incumbent can
only improve. For a point inside the camera's field of view on both axes,
the orthogonal full-image constraint of each strip is already satisfied:
do not expect this extra test to beat the ordinary rings there.

**Widths.** Differences of signed 30-bit coordinates are below 2³⁰
in magnitude; each square fits i64 and their sum is below 2⁶². Each
active excess is below 2⁴⁴, A,B₂ < 2²⁹, |C| < 2²⁶, Δ < 2⁵⁸.
Thus Δ fits signed 64 bits. Each weight has magnitude below 2⁷⁴,
|L| < 2¹¹⁹ and D Δ < 2¹²⁰. The comparisons widen before products.
No certificate runs while there is no incumbent. Even the maximum
raster's linear ID is below 2²⁶.

**Data-dependent bound.** For a nonempty frame let R² be D at the
true nearest hit. With M the largest absolute pixel offset on either
axis, let K = ⌈(ε + R √(f²+M²))/s + 1/2⌉. Every winning pixel lies
within K pixels of the seed in each axis by the single-plane test,
allowing half a pixel for rounding (clipping cannot increase the gap).
The ring expansion covers that square or certifies its skipped sides
within K rounds. Once the optimum is known, a strip beyond K fails
the same single-plane test. Therefore at most min(N,(2K+1)²) records
are read by the trusted ring traversal. With all holes there is no
R and every record is read. Worst case Θ(N), O(1) auxiliary space.
The checked path always takes Θ(N).

## Untimed diagnostics

See [all counters](organized-work.txt). From `nearest_neighbor/oneshot/`:

```sh
g++ -std=c++20 -O3 -march=native -ffp-contract=off -Wall -Wextra -Werror -I.. organized_work.cpp -o organized_work
./organized_work
```

Five rules: `window` cuts once around a seeded projected rectangle,
`rings` updates one-face strip bounds after each edge, `planes` and
`dual` recursively bisect the longest dimension to ≤16-pixel leaves
with single or paired constraints, and `joint` is the paired ring
method. The recursive and static-window methods include a repeated
seed in `records` if visited again. `boxes` counts bound tests;
`pairs` and `pair_reject` count paired tests and their extra rejections.

GCC 14.2.0: 5,010 cases **per rule**, each through trusted and checked
calls vs an independent exhaustive unsigned-128 oracle. Includes
quantized duplicate coordinates, different tie IDs, empty/sparse and
thin rasters, depth extremes, queries outside or behind the camera,
maximally wide/tall inputs and malformed metadata. Also passed portable
UBSan and native ASan+UBSan with `-mprefer-vector-width=256`,
`ASAN_OPTIONS=detect_leaks=0:detect_stack_use_after_return=1`.

**Admission costs.** On a 76,800-pixel sparse fixture with 9,633
returns, seven JointRing queries visited 1,067 records, computing 124
distances. Validating each time added 537,600 pointwise checks. One
all-missing query touched all 76,800 records plus 76,800 for admission.
One intentionally misplaced final row hid a zero-distance hit and the
trusted search returned a wrong answer. The checked call rejected it,
as it also rejected an arbitrary reversal of a valid raster.

Dense synthetic tests vary **depth**, not uniform 3D volume. The raster
is fixed with f=7w/8, near=4096 and far=8192; independent integerized
uniform or fourth-power depths project onto its pixel rays. No fixture
is a real camera capture. For each size/law, seven separate queries
are drawn per class: inside the field, past two edges at once, in front
of the near plane or behind the camera. Totals below count original
site reads, not physical DRAM traffic or wall time.

| N | Depth | Queries | Single-face rings | JointRing | Unstructured scan |
|--:|:--|:--|--:|--:|--:|
| 12,288 | Uniform | Inside | 200 | 200 | 86,016 |
| 12,288 | Uniform | Corner | 413 | 209 | 86,016 |
| 12,288 | Uniform | Front | 1,573 | 1,573 | 86,016 |
| 12,288 | Uniform | Behind | 3,859 | 3,859 | 86,016 |
| 12,288 | Quartic | Inside | 159 | 159 | 86,016 |
| 12,288 | Quartic | Corner | 311 | 111 | 86,016 |
| 12,288 | Quartic | Front | 95 | 95 | 86,016 |
| 12,288 | Quartic | Behind | 95 | 95 | 86,016 |
| 76,800 | Uniform | Inside | 310 | 310 | 537,600 |
| 76,800 | Uniform | Corner | 1,285 | 242 | 537,600 |
| 76,800 | Uniform | Front | 3,340 | 3,340 | 537,600 |
| 76,800 | Uniform | Behind | 12,904 | 12,904 | 537,600 |
| 76,800 | Quartic | Inside | 225 | 225 | 537,600 |
| 76,800 | Quartic | Corner | 1,012 | 108 | 537,600 |
| 76,800 | Quartic | Front | 132 | 132 | 537,600 |
| 76,800 | Quartic | Behind | 95 | 95 | 537,600 |

The two-face test cut corner reads by 1.98–9.37× vs the ring comparator,
but **matched** its counts in all 12 other groups. Extra arithmetic may
outweigh fewer visits. The full SIMD scan (with and without prefetch),
Stripe, kd32, bvh64, flat8 and facet8 were also required to match every
dense answer. The counter fixture built each index once per frame;
its reported leaf lanes, nodes and cells are **query only**. Each fresh
build must first read at least N records and pay construction cost.
No elapsed-time or first-answer comparison is implied by these counts.
