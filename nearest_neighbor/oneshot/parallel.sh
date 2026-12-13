#!/bin/sh
# Run from nearest_neighbor/oneshot. Does not alter the regular kernels.
set -eu
flags='-std=c++20 -O3 -Wall -Wextra -I.. -pthread'
g++ $flags parallel_check.cpp -o parallel-check
./parallel-check
if [ "${1-}" = "--portable" ]; then exit 0; fi
if ! grep -qw avx2 /proc/cpuinfo; then
    echo 'compile the optional benchmark on an AVX2 Linux machine' >&2
    exit 1
fi
tmp=$(mktemp -d)
trap 'rm -f "$tmp"/cross.hpp "$tmp"/cross_kernel.cpp "$tmp"/raw_scan.hpp "$tmp"/raw_pairs.hpp "$tmp"/k*.o; rmdir "$tmp"' EXIT
# Only the front-end view type changes. No source body changes, slicing
# copies, or separate algorithm implementations for the direct controls.
for h in cross.hpp raw_scan.hpp raw_pairs.hpp; do
    grep -q 'std::vector<Point>' "$h"
    sed 's/std::vector<Point>/std::span<const Point>/g' "$h" > "$tmp/$h"
done
cp cross_kernel.cpp "$tmp/"
flags="$flags -DXNN_STREAM8 -I$tmp -I. -march=native"
g++ $flags -mno-avx512f -c "$tmp/cross_kernel.cpp" -o "$tmp/k2.o"
if objdump -d -M intel "$tmp/k2.o" | grep -Eq 'zmm|[ {]k[0-7]'; then
    echo 'unexpected mask or ZMM register in AVX2 controls' >&2
    exit 1
fi
objdump -d -M intel "$tmp/k2.o" | grep -q ymm
if [ "${1-}" = "--avx2" ]; then
    flags="$flags -mno-avx512f"
elif [ -n "${1-}" ]; then
    echo 'usage: sh parallel.sh [--portable|--avx2]' >&2
    exit 1
elif grep -qw avx512f /proc/cpuinfo && grep -qw avx512vl /proc/cpuinfo; then
    g++ $flags -c "$tmp/cross_kernel.cpp" -o "$tmp/k512.o"
    objdump -d -M intel "$tmp/k512.o" | grep -q zmm
else
    flags="$flags -mno-avx512f"
fi
g++ $flags parallel_check.cpp -o parallel-check-native
./parallel-check-native
g++ $flags parallel_main.cpp "$tmp"/k*.o -o parallel
./parallel
