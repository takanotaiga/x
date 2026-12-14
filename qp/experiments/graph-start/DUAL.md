# Dual-transfer amendment, before the fresh draw

In development, all 16 known chain witnesses passed but 9 stock-backed
retries left tiny nonzero duals on the strictly redundant leading boxes.
That is a **failure** of the literal raw zero-dual gate in PLAN.md. Keep
that outcome and score the uncorrected screen on the fresh inputs too.

Test a second candidate under the same numerical and coverage thresholds.
Each artificial box has exactly the same row as the corresponding original
box. Transfer its multiplier to that original row, then assign exactly
zero to the artificial row. This preserves stationarity in real arithmetic,
but not necessarily signed complementarity or the objective bound. Require
all artificial boxes strictly slack, a maximum incoming artificial
multiplier of at most 1e-12 in absolute value, identical witness after
lifting, a new original-only floating-point check on the resulting x,y and
the independent rational original-only gate. Never modify x. Record all
transfers and peak incoming artificial multipliers. No retry of the fresh
screen to change the algorithm or the thresholds.
