# PLY27 sanitizer exception

**The default GCC 14.2 ASan+UBSan build failed.** Keep this separate
from the native optimized correctness pass. All tests used only the
synthetic [PLY27 fixture](FUSED32.md) on the same x86-64 Xeon Platinum
8573C, Debian GCC 14.2.0-19. Clang was not available for an independent
build.

```sh
flags='-std=c++20 -O1 -march=native -Wall -Wextra -ffp-contract=off -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer'
g++ $flags ply27_test.cpp -o ply27_asan
# Observed failure here; default fake-stack option was true.
ASAN_OPTIONS=detect_leaks=0 ./ply27_asan
# Narrower coverage: same binary, stack-use-after-return checking disabled.
ASAN_OPTIONS=detect_leaks=0:detect_stack_use_after_return=0 ./ply27_asan
# Separate workaround: keep the extra fake-stack check, change codegen preference.
g++ $flags -mprefer-vector-width=256 ply27_test.cpp -o ply27_m256
ASAN_OPTIONS=detect_leaks=0:detect_stack_use_after_return=1 ./ply27_m256
```

The latter two configurations each passed 272 valid and 323 rejection
cases for each of eight methods. The width preference does not remove
explicit AVX-512 intrinsics. Leak detection was not tested.

## Isolation

The ordinary-width instrumented fixture reproducibly raised a SEGV
inside `cols_rivet`, specifically the existing trusted adaptive
128-block queue control while initializing a 72-byte exact-distance
temporary. This is **not** an ASan report of an invalid PLY record or
of a use-after-return.

* Disassembly of the failing binary at text offset `0x5fc1e` showed
  `vmovdqa64 %zmm2,-0x600(%r15)`, a store requiring a 64-byte-aligned
  destination. This generated code uses an ASan frame of size `0x8e0`
  and places its end in `r15`. The destination is frame base + `0x2e0`.
* A separate diagnostic build logged the alignment remainder of the
  unchanged return from `__asan_stack_malloc_6(0x8e0)`. The fake frame
  base was 0 modulo 64; the generated destination was 32 modulo 64.
  The wrapped build faulted at the same aligned instruction. The
  temporary satisfied the C++ type's 8-byte alignment, not the emitted
  aligned ZMM instruction's 64-byte requirement.
* In a private diagnostic copy, explicitly using an unaligned zero
  store moved the fault to the subsequent aligned ZMM **load** of
  that same temporary. Making both initialization and copying use
  noinline unaligned loads/stores passed with the fake stack enabled.
  No changes to the published binary32 or queue headers were made.

This points to a compiler/instrumentation alignment interaction in
this particular build, not a universal diagnosis. Offsets can change
with compiler options, inlining and translation-unit layout. The
default configuration remains a failure; the other runs are distinct
checks and not a waiver of that result.
