# R1: preregistered synthetic exact screen

Hypothesis: on raw input, the present adaptive model's probability of a
large residual still uses a prefix and suffix model on magnitude. Its
binary decisions need not reflect the distribution of actual byte values
at a boundary or near disagreement between spatial and temporal predictors.
Instead learn empirical distributions in several translated/reflected
byte coordinates and code the **same pixel event** from their mixture.
Test that single replacement without changing motion decisions, picture
order or the signaled regression filter bank. No training corpus, external
weights, sidecar, resampling or denoising.

Base: `1e60e358b3cddbad293d7208ba5c548ea2e33846`. Freeze the candidate,
harness, stimuli and this decision rule together before drawing two fresh,
distinct 63-bit seeds. Use all four families for each seed. No seed retries,
alternative sizes, refits or public video data. Single measurement pass
on one idle logical CPU, address space <=4 GiB, wall budget 300 s. Seven
194x114 YUV420p8 frames per case, including non-aligned edges. Pan tests
coherent subpixel translation with a moving occluder, grain adds fresh
heteroscedastic and fixed-pattern noise, detail warps several spatial
frequencies, cut switches palettes abruptly. Synthetic development only.

- M = pinned unmodified encode-mix (GAL7); B = pinned unmodified
  encode-best (whole-file choice among the existing exact plans).
- R = encode-ring alone (experimental tag 240); S = encode-ring-safe
  choosing the shorter complete stream between B and R, ties to B.
  Require S byte-for-byte equal to the winning stream; report how often
  S picks R. Report every R loss, not just selected winners.
- Score complete files: 16-byte header including profile and checksum,
  8 bytes of length/CRC per frame and every byte of range-coded payload
  including termination, anchor decisions, motion, filters and samples.
  Individually validate packet boundaries and checksums. Check M from the
  patched encoder matches the unmodified stream. Decode M, B, R and S as
  separate processes without input files and require byte equality to the
  complete source. Also require portable-build R decode to match.
- Primary advancement gate on **R alone**: >=2% unweighted geometric
  mean byte saving vs M **and** B, shorter than both controls on both
  seeds in >=3 of 4 families, and <=2% worst regression vs either control
  on any input. All validation checks mandatory. Do not silently exclude
  a failed case. No timing or superiority claim: only a signal to ask for
  an independent held-out test if the gate passes. Failure archives one
  negative screen without changing defaults. No external-codec inference.
