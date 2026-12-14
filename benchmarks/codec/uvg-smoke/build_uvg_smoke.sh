#!/bin/sh
# Single-job, 8-bit Linux x86-64 AVX2 build without running the project test suite.
set -eu
export LC_ALL=C
src=$(cd "$1" && pwd)
mkdir "$2"
out=$(cd "$2" && pwd)
cd "$src"
test "$(git rev-parse HEAD)" = d008a00335bf8874109b031d53606e6dd9cb88e4
git diff --exit-code HEAD -- src
test -z "$(git ls-files --others --exclude-standard src)"
test ! -e src/version.h
sed -e 's/@PROJECT_VERSION@/0.8.1/g' \
    -e "s/@UVG_COMPILER_STRING@/GNU $(gcc -dumpfullversion)/g" \
    -e "s/@CMAKE_BUILD_DATE@/$(git log -1 --format=%cs)/g" \
    src/version.h.in > "$out/version.h"
# Same source set as the pinned CMakeLists.txt, including its AVX2 exclusion.
set -- src/*.c src/extras/libmd5.c $(find src/strategies -type f -name '*.c' \
    ! -name encode_coding_tree-avx2.c | sort)
gcc -O3 -DNDEBUG -DUVG_DLL_EXPORTS -DUVG_BIT_DEPTH=8 \
    -march=haswell -I"$out" -Isrc -Isrc/extras -Isrc/strategies \
    "$@" -o "$out/uvg266" -pthread -lm
