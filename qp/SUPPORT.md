# Signed support probe: knowing the active rows is cheap, finding them isn't

A bounded **planted development diagnostic**, not a solver release.
[Protocol](SUPPORT_PROTOCOL.md) · [Pre-execution source hashes](support-freeze.sha256) ·
[All 456 measured calls](support.csv) · [Per-group summary](support-summary.csv).

The causal path, which receives only P,A,q,l,u, certified **6 of 14**
groups. Compared with the fastest verified external solver for each group:

- **4 faster and verified**: dense_spd 192, links16 256, random 256 and random 768.
- **2 slower and verified**: dense75 96 and dense_spd 96.
- **8 not verified**: no speed ratios. These are failures, not exclusions from
  the denominator. Across all 14 groups that is four usable wins and ten non-wins.

The privileged oracle knew the signed support but not the point or multiplier
magnitudes. It met the ≤⅔ wall-time screen on 4/4 singular dense and 3/4
linked groups, plus 4/6 others. This clears the predetermined **review only**
screen. It does not establish that real support identification can be fast
enough, and no deployable speed ratio follows from supplying solution labels.

## What the predictor cost

Times below are microseconds, medians of three fresh instances. Predictor
includes spectral estimation, 64 steps and trace logging; percent is median
predictor time divided by median causal wall time. The latter also charges
input conversion, copies, assembly, ordering, factorization, two fixed-face
corrections and output. The oracle column is the cheaper **eligible** median
from one or two corrections, with labels supplied before timing. A dash means
neither certified. Only the causal result column judges performance without
privileged inputs. The control column is the fastest eligible external wall.

| Family | n | Control | Oracle | Predictor | Share | Causal wall | Missing / extra signs | Causal result |
|---|---:|---:|---:|---:|---:|---:|---:|---|
| dense25 | 96 | 2,385 | 337 | 1,328 | 79% | 1,688 | 1 / 4 | invalid |
| dense25 | 192 | 7,016 | 1,351 | 5,004 | 78% | 6,404 | 2 / 8 | invalid |
| dense75 | 96 | 1,424 | 310 | 1,422 | 79% | 1,794 | 0 / 0 | slower |
| dense75 | 192 | 6,653 | 1,011 | 5,120 | 80% | 6,403 | 2 / 1 | invalid |
| dense_spd | 96 | 1,218 | 279 | 1,344 | 76% | 1,764 | 0 / 0 | slower |
| dense_spd | 192 | 6,611 | 935 | 4,930 | 84% | 5,899 | 0 / 0 | faster |
| links16 | 256 | 1,566 | 375 | 158 | 24% | 654 | 0 / 0 | faster |
| links16 | 768 | 7,617 | — | 500 | 27% | 1,830 | 1 / 1 | invalid |
| links3 | 256 | 3,242 | 430 | 163 | 26% | 630 | 1 / 0 | invalid |
| links3 | 768 | 43,636 | 1,810 | 751 | 25% | 2,961 | 0 / 2 | invalid |
| random | 256 | 7,165 | 717 | 242 | 24% | 1,026 | 0 / 0 | faster |
| random | 768 | 73,760 | 5,906 | 803 | 11% | 6,999 | 0 / 0 | faster |
| ties | 256 | 4,372 | — | 157 | 24% | 645 | 0 / 19 | invalid |
| ties | 768 | 33,042 | — | 540 | 21% | 2,622 | 0 / 40 | invalid |

The prediction cost was a median **78.9% of dense wall time**. Even when the
predicted support was exact, prediction by itself nearly consumed or exceeded
the fastest control's entire wall in both 96-variable dense losses. In sparse
cases, building the factor instead consumed a median **51.6% of wall time**.
For random 768, 5,095 structural lower slots grew to 66,935 factor slots
(13.1×); building that factor took 5,603 µs of 6,999 µs. The verified
v16 path already needed just 4,297 µs there. A win against external controls
is not necessarily an improvement over the library.

## Errors matter more than average support recall

Across the 14 cases the predictor found 1,891, 2,003 and 2,021 of the 2,028
signed witness entries at steps 8, 32 and 64, respectively. At step 64 it
still missed 7 and introduced 75 extras. This counts incorrect signs as
both missing and extra, not as correct just because the row index matches.
There were 5,598 signed additions and 3,502 removals including the initial
transition from zero. Exact signed support first appeared at iterations 39,
34, 40, 63, 56 and 57 respectively for dense75 96, dense_spd 96/192,
links16 256 and random 256/768. On these groups it stayed exact to the end.
No other group ever had the witness's exact signed support in 64 steps.

- One missed signed row on links3 256 left an absolute primal violation
  of 3.67×10⁻⁴ despite 1.22×10⁻¹³ stationarity. Two extra rows on
  links3 768 gave a normal-cone residual of 0.175.
- Even with the privileged support, links16 768 had a normal residual of
  0.287 and signed complementarity of 0.193 after two corrections despite
  stationarity below 3×10⁻¹⁴ and relative objective error below 3×10⁻¹⁴.
  Fixed-face solves can return multipliers inconsistent with the chosen side.
- Oracle two-correction primal violations on ties 256/768 were 3.44×10⁻⁶
  and 1.81×10⁻⁵, above the 10⁻⁶ threshold. The duplicated and almost
  parallel faces also admit ambiguous or fragile signed labels. A different
  support need not be wrong; **original-coordinate tests**, not exact label
  coincidence, decide validity.

## Controls and interpretation

Dense PIQP was the fastest verified external in all six dense groups, sparse
PIQP in all four linked groups, and OSQP in the remaining four. OSQP's four
intervals each certified 12/14; both links3 sizes reported solved inaccurate.
Sparse PIQP certified 13/14 (ties 256 reported solved, but normal residual
1.067×10⁻⁶). Sparse ProxQP certified 13/14 (ties 256 reported primal
infeasible despite the exact witness). Dense PIQP and ProxQP each certified
6/6. v16 with opt-in cold acceleration certified 13/14 (dense25 192 reached
its limit). Oracle one-correction only certified 10/14, two-correction 11/14.
No group timed out. No public or prior confirmation data were used.

These are modest-size dyadic constructions, not estimates for general
unplanted problems. The small repeat count and shared machine limit timing
precision. In particular an oracle run with two corrections occasionally
timed faster than one. No active-set line search, fallback or repeated
rank-update algorithm was implemented. The tested causal path is not a
replacement for the current solver. No solver source or default changed.
