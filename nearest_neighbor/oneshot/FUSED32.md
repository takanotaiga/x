# PLY27: fuse an exact first answer into vertex decoding

**Design and synthetic correctness only. No real-data timing or speedup
claim.** This isolated fixture is for a caller that already knows the query
and the expected file identity. It is not an index, general PLY reader,
raw-AoS improvement, or change to either binary32 API. It does not replace
the [previous native-column experiment](MEASURED32_RESULT.md).

## Contract

Inputs are a bounded byte span, expected SHA-256, one finite binary32 XYZ
query and exactly 21 sorted, distinct, in-range zero-based vertex ordinals
to withhold. The source layout matches the 355-byte structural header of
the [pinned reconstruction](MEASURED32_INSPECTION.md): binary little-endian
PLY 1.0 with 27-byte records beginning with three IEEE binary32 coordinates
at offsets 0, 4 and 8. The remaining three color bytes and three binary32
normals are ignored. This specification accepts LF line endings, a header
up to 4,096 bytes, optional leading comment records, and exactly these
properties in this order. Require total size ≤10 MiB, exact body length
and more than 21 vertices. No extra element or trailing data.

Each method independently:

1. Checks the size cap, hashes **all input bytes** with the same no-copy
   SHA-NI function and compares with the expected digest. This is a
   separate read pass; only the parse and search are fused. No hashing
   shortcut or zero-copy file mapping is assumed.
2. Checks header and count constraints, the query, the exclusion list and
   every vertex XYZ, including excluded rows and rows after a zero result.
   Rejects non-finite coordinates and unsupported floating environments
   (including FTZ, DAZ or non-nearest rounding). Strict FP and default
   masked exceptions required. Exclusion-list validation and application
   are part of every call; constructing it is not.
3. Returns the original source ordinal, breaking ties by the lowest
   ordinal, and all nine words of the exact squared distance scaled in
   units of 2⁻²⁹⁸. See the [numeric argument](BINARY32.md). There is no
   narrowing, scaling or coordinate sorting.

## Fixed methods

* **fused4** (candidate): read two 64-byte vectors at offsets 0 and 44
  inside each 108-byte four-row group. One VBMI byte permutation gives
  four X, four Y, four Z values, and four duplicate X values. Validate
  finite bits and intersect three closed intervals by shifting the masks
  four and eight lanes. Re-evaluate survivors in binary64 with exact
  dyadic comparisons on overlap. The conservative radius and endpoints
  are those of the [trusted binary32 controls](TRUSTED32.md). A stale
  bound within a group can only add comparisons.
* **full16** and **cube16** (other fused SIMD): same four-row byte
  permutation, transpose four groups into 16 XYZ lanes. Either evaluate
  every full vector lane in binary64 or apply the same closed intervals
  directly on three vectors. Scalar tails use partial sums. **partial**
  is a separate fused scalar partial-distance control.
* **cols_full**, **cols_cube**, **cols_rivet**: use the same 16-row
  decoder and validation to compact all retained sites directly into
  three allocated native columns. Search using trusted SIMD2048,
  cube512 or Rivet, respectively. No double-validation tax. Translate
  the retained rank back to its original ordinal inside the call.
* **tile_full**: compact into reusable 2,048-row columns, run trusted
  SIMD2048 on each tile, and merge exact hits in rank order. This denies
  the candidate an artificial advantage over a small-buffer decoder.

All segment boundaries honor exclusions. The 64-byte loads end at byte
107, never requiring input padding. Mask filtering cannot discard a
competitor: a point at most the incumbent distance away lies in all
three outward-rounded intervals. Full SIMD and scalar comparisons use
the same binary64 error envelope, squared-distance expansion and exact
tie test. A monotone retained-to-source map preserves tie order.

All methods do Θ(N) work. Fused methods need no dynamic XYZ storage
but are not alone in using constant scratch. With the previously
inspected 342,132 retained rows, **predicted** peak XYZ allocation is
4,105,584 bytes for whole columns, 24,576 bytes tiled, zero for each
direct method. This is not a process peak or timing result. It excludes
the common input span, stack, allocator overhead and small digest scratch.

## Untimed reproduction

Run in the same directory as the checked and trusted headers and
`measured32_digest.hpp` dependencies. Requires x86 SHA-NI, SSSE3,
AVX-512F/BW/DQ/VBMI on this experimental target. No file input or
benchmark interface exists in this executable.

```sh
g++ -std=c++20 -O3 -march=native -ffp-contract=off -Wall -Wextra -Werror ply27_test.cpp -o ply27_test
./ply27_test
```

Native Xeon Platinum 8573C, GCC 14.2.0: all eight paths passed **272
valid and 323 rejection cases each**, checked against the independent
18-limb integer oracle. Cases include unaligned and short records,
scattered and consecutive exclusions, equal distances across tiles,
subnormals, overflow of naïve binary32 arithmetic, loss of distinctions
in binary64, NaNs/infinities in each axis including withheld vertices,
malformed lengths and headers, incorrect digests, invalid exclusion
lists and unsupported floating modes. The SHA-NI result was checked
against the independent scalar digest across tail lengths, fixtures
and known SHA-256 answers for `abc` and a million copies of `a`.
See [the sanitizer exception](PLY27_SANITIZER.md); the default sanitizer
configuration did **not** pass.

## Decision before any future performance test

No measured body was accessed and no timing was performed in this
study. If a separate preregistration is approved, freeze methods, query
order, compiler/ISA, call conditioning, repetitions and scoring before
starting. Use the existing verified local source only, no new download;
keep the [63 queries and split](MEASURED32.md) identical. Verify the
publisher MD5 and the three reviewed SHA-256 pins before the study.
Generating queries, deriving omissions and producing oracle results
must be outside timing; pass the same point and exclusions to each
method. Do not supply geometry metadata or a precomputed index.

Report **separate** wall/CPU distributions from (a) existing resident
bytes, (b) a freshly opened local file read in full, including input
allocation, short-read handling and close, and (c) deliberately warmed
resident bytes. Each includes the common per-call SHA-256, header,
validation, every temporary allocation/free and complete exact result.
Report file-read, hash-only and parse/search diagnostics separately;
never subtract them to manufacture a speedup. Do not imply cold storage
without control over the OS page cache. Record scratch high water with
the common byte buffer and temporary XYZ storage separated. Compare
against the best other fused path as well as tiled and all full-column
methods. If the shared hash or I/O dominates or the fused direct control
matches it, the result is a space tradeoff, not a meaningful speed win.
