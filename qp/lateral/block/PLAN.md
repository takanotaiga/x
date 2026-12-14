# Block follow-up: design and decision before implementation

The archived Reverse path worked when the active set stayed small; all
480 crowded calls (18 contacts) fell back to stock. All five previous
sequences are development data now. Do not change that archive or stock.
Test a separate hybrid: retain Reverse for sparse hits; after a refusal
contract paths of active differences and eliminate pinned components.
Add/drop constraints in blocks, cap the number of face solves at 16 and
expose all retries. If neither route passes the original-unit guard,
charge a complete fresh stock solve and recheck. No prior face hint for
a new sequence, no precomputed solver state, no oracle routing.

## Fixed problem families

Same 50 variables, A = [I; D], strong convexity and strict interior
assumptions as Reverse. Include all five old 40-frame sequences, then
generate five new 40-frame sequences from one random public 64-bit seed
drawn **after source freeze**. Use full-rank changes in dense SPD Gram
matrices. Construct signed contacts via the linear term, never pass the
contact schedule to any solver. Require unmodified exact audit on these
binary64 QPs; the construction itself is not the accuracy oracle.

* moving18: 18 moving box contacts, replacing two per frame.
* density: vary between a few and nearly 40 box contacts, increasing and
  decreasing within the same sequence.
* ladder: six chains of adjacent active differences, each with a pin.
* mixed: change random chains and scattered pins every four frames.
* churn: random mixed topology and sign changes every frame; diagnostic
  stress, not a primary gate.

## Gates and timers

1. Solved status, common timed numerical guard and all five independent
   original-unit 1e-6 checks (including the normalized objective interval)
   on every frame of every scored cell. Report failures and stock fallback
   counts, not just successful latencies. No ranking without eligible
   stock and at least one eligible dense HPIPM control.
2. Sparse regression: on sweep, switch, bend and scattered, no stock
   fallback, p50 <=1.20x and p95 <=1.50x archived Reverse in this run.
3. Development repair on crowded, plus **separate** replication on each
   of moving18, density, ladder and mixed: zero stock fallbacks and
   p50 >=1.5x and p95 >=1.25x faster than the fastest eligible of all
   12 controls (minimize each statistic separately). Report every miss;
   claim a full pass only if all non-diagnostic gates pass.
4. Reuse only. Original 11 native dense wrappers and archived Reverse vs
   hybrid. One discarded then 13 measured passes in rotated method order;
   ordered sequence from empty per pass. p50 and nearest-rank p95 of all
   520 calls per cell; report first median and inclusive mean. Wall clock
   from dense input through setup, updates, rejected sparse attempts,
   all projections, fallback, verification, output copies and destruction.
   Same exact dyadic/Fraction audit outside the native clock. No horizon,
   conversion from trajectories, Python dispatch, file I/O or exact audit
   in the native service time.
5. Single thread on one logical CPU, >=90% core and aggregate idle over
   one second just before timing, 4 GiB address-space limit and 480 s
   watchdog. Untimed smoke and sanitizers first. No retuning, new seed or
   timing rerun after observing the new replay.
