# Gale six-tap phase filter: differential and timing checks

This change accelerates the existing interior-block filtering calculation.
It does **not** change the syntax, quantizer, weights, or reported sizes.
The boundary path remains scalar. The explicit SSE2 path is selected when
`__SSE2__` is defined and `XCODEC_PORTABLE` is not.

## Independent sample check

Run from `codec/`. These commands need no video input.

```sh
flags="-std=c++20 -O3 -march=native -ffp-contract=off -Wall -Wextra -Wpedantic -Werror"
g++ $flags test_phase.cpp -o test-phase
./test-phase --time
g++ $flags -DXCODEC_PORTABLE test_phase.cpp -o test-portable
./test-portable --time
g++ -std=c++20 -O2 -DXCODEC_PORTABLE -fno-tree-vectorize -ffp-contract=off \
  -Wall -Wextra -Werror test_phase.cpp -o test-noauto
./test-noauto
g++ -std=c++20 -O1 -g0 -ffp-contract=off -no-pie -fsanitize=address,undefined \
  -fno-sanitize-recover=all test_phase.cpp -o test-san
ASAN_OPTIONS=detect_leaks=0 ./test-san
```

The test performs direct scalar 6×6 convolution as an independent oracle.
It checks all horizontal and vertical subpixel phases, positive and
negative displacements, saturated and random samples, tiny images, edge
replication, interior blocks and untouched padding. All four builds matched
the oracle byte for byte on 103,680 blocks. The FNV-1a values include
the initialized output padding; equality is checked before hashing.

| Plane | Blocks | Phase pairs | FNV-1a 64 |
| --- | ---: | ---: | --- |
| 16×16 luma | 20,736 | 64 | `bb37f5d08ed11bdd` |
| 8×8 chroma | 82,944 | 256 | `e5ddb3ee78f20a3d` |

## Timed subset

Intel Xeon Platinum 8573C x86-64, shared host with nine logical CPUs
visible. Debian GCC 14.2.0-19. Single-threaded, no affinity pinning.
The two timed builds differ only by `-DXCODEC_PORTABLE`; compiler
auto-vectorization remains enabled in both. Each of three trials runs
400,000 deterministic interior blocks of a synthetic 1920×1080 plane,
including output summation. Times are wall-clock seconds. Omit
`--time` to run only the deterministic check.

| Block | Explicit SSE2 | Portable | Output sum | Portable/SSE2 median |
| --- | --- | --- | ---: | ---: |
| 16×16 | 0.110045, 0.111399, 0.108508 | 0.232992, 0.255440, 0.238255 | 13,056,303,069 | 2.17× |
| 8×8 | 0.036599, 0.035953, 0.035441 | 0.143380, 0.242014, 0.147674 | 3,264,120,397 | 4.11× |

These are **kernel-loop** ratios, not general encoder or decoder speedups.
Shared-host timings are noisy. Executable hashes identify the local builds,
not a cross-compiler reproducibility guarantee.

## End-to-end check

On the 3840×2160 first-eight-frame I420 prefix, the previous and updated
native builds produced byte-identical GAL12 streams when refining the
same GAL11 Q24 input, and both decoded the same samples. Both pairs were
checked with `cmp`. The single observed wall times for refinement were
13.419 s before and 9.030 s after; standalone decode was 18.168 s before
and 10.364 s after. **The refinement times exclude the initial GAL11
encode**, which took 64.766 s in this run. Both CLI builds used GCC with
`-std=c++20 -O3 -march=native -ffp-contract=off -Wall -Wextra -Wpedantic`.
This prefix is not a timing result for the full recording.

SHA-256 fingerprints:

```text
C++ before    22887cb8e4735e1205942df297a80a25bfe301d9945f11bb7477e1070a96d5d1
C++ after     3700b075c9ed1133e4845de77e32ae612d695a6381c2d2e2fd293033c8d2fad1
test source   b4e742a0af8e3e1dc6f0b10f9cd764773395929c67b1e88f94aca350c1334084
test-phase    ce5be6fde0c9735020c314d905530401fdb3562ac8f02b3ef86b5514dbb2aece
test-portable 9a60f376d5372104ab66e196bba52127199a619ba05f3bf5f4978ed894de6d35
test-noauto   abd3b3ce43367f447eb812e7d3951bc940eaf909419a748461ca15743c25ba5d
test-san      ad3ccbe30b802fe66104a8b27b7daa88debea292a91f095634a06a4fabb484ca
CLI before    e2b787e495e4166c80b22ca4044a30db00679eea9bed50295619bdde43aa5d3a
CLI after     0e09e902b5db1d1c57f68d73e59ba10392fc5f239adf6edf2e19f079cb1de9f9
raw prefix    c413ab4e3d130baabc2edc39754e82560691c8df7f716b76215242042cb3e501
GAL11 base    0b2ba130d413890acfa16ffd5cdbeaefd459d22629f93afcc8e800aa6b2dee74
GAL12 output  b5700a25a25c98492a7e13679890b649bbe537c48869010980c9a42bed18ba7d
decoded I420  0293ae77d6aab89471d0dab6b18e95506d944c7fb0c67128ce94274a6fe89c4a
```
