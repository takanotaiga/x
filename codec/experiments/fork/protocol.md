# Fork: reachable-symbol calibration for exact video

Hypothesis: conditioning GAL10's exponential-Golomb head, suffix and sign
on reachable bytes, a local amplitude estimate, and causal prediction
votes can improve exact size over **encode-best**, not just over GAL7.
Implement one experimental profile (241); no changes to published codec
behavior. Charge full files; use one process per standalone decode,
no side data. No throughput claim. Source: main at 733d2cc1a986337b2648f729c4e8c6fc12e83546.

* Development: two independent positive 63-bit seeds drawn after the
  code, generator and these criteria are frozen. Each uses all four
  synthetic histories of the released ring-cdf stimulus (194x114x7).
  Compare F = best of the two Fork motion plans, **no fallback**, versus
  B = unmodified encode-best on all eight. Use whole-file sizes and
  byte-exact decodes for B, F and a portable F decoder. Test syntax
  boundaries, packet CRCs and independently compiled decoder before
  interpreting any ratios. No seed retries or changes after drawing.
* To spend the transfer set, require: F smaller than B on both seeds in
  at least three families, geometric mean F/B <=0.98 and byte sum F/B
  <=0.995, with no case >1.015. Otherwise keep as a negative screen.
  This is a development gate, not a large improvement by itself.
* Transfer if the gate passes: first eight complete CIF frames, native
  352x288 I420, unresized, for each Xiph derf Y4M: akiyo, bus, coastguard,
  foreman and mobile. No source honored as blind beyond the scope of this
  experiment. No post-draw refits. Compare F and B plus lossless x265
  slow, libaom AV1 CPU-used 3, FFV1 v3 context 1 and x264 veryslow.
  Count all elementary bytes (FFV1 video packets plus codec private).
  Fresh full decodes must match all source bytes. Report F and B versus
  the smallest exact external control per input, and F versus B. Require
  >=2% geometric mean saving versus B, >=1% summed saving versus B,
  at least four strict wins over B, no >1% regression versus B and
  all five smaller than the smallest tested external reference for a
  recommendation to continue. No broad claim without broader tests.
* Single-threaded Gale processes. Up to two concurrent workers, 4 GiB
  address space per child, 120 seconds per scored encode or decode.
  Failure to access a planned input is not a win or a reason to substitute.
  No demo, original metadata, media bytes, or streams in the report.
