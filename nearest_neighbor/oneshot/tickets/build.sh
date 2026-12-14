#!/bin/sh
# From nearest_neighbor/oneshot, choose a path outside the source tree.
set -eu
out=${1:?supply a new build directory}
mkdir "$out"
for f in avx2 avx512f avx512vl avx512bw bmi2 clflushopt; do
    grep -qw "$f" /proc/cpuinfo || { echo "benchmark needs $f" >&2; exit 1; }
done
flags='-O3 -std=c++20 -pthread -Wall -Wextra -Wno-maybe-uninitialized -Wno-uninitialized'
for m in portable avx2 native; do
    case "$m" in
    portable) isa='-mno-avx -mno-avx512f';;
    avx2) isa='-mavx2 -mno-avx512f';;
    native) isa='-march=native';;
    esac
    g++ $flags $isa -I.. -I. tickets/check.cpp -o "$out/check-$m"
    "$out/check-$m"
done
# Stock benchmark sources use vector parameters. Substitute span views
# in a private build directory so no method copies a subrange to enter.
for h in ../exact_nn.hpp compact.hpp cross.hpp raw_scan.hpp raw_pairs.hpp; do
    grep -q 'std::vector<Point>' "$h"
    sed 's/std::vector<Point>/std::span<const Point>/g' "$h" > "$out/${h##*/}"
done
cp cross_kernel.cpp "$out/"
flags="$flags -march=native -DXNN_STREAM8 -include span"
g++ $flags -I"$out" -I. -mno-avx512f -c "$out/cross_kernel.cpp" -o "$out/avx2.o"
objdump -d -M intel "$out/avx2.o" > "$out/avx2.asm"
grep -q ymm "$out/avx2.asm"
if grep -Eq 'zmm|[ {]k[0-7]' "$out/avx2.asm"; then exit 1; fi
g++ $flags -I"$out" -I. -c "$out/cross_kernel.cpp" -o "$out/native.o"
objdump -d -M intel "$out/native.o" | grep -q zmm
g++ $flags -I"$out" -I. tickets/bench.cpp "$out/avx2.o" "$out/native.o" -o "$out/bench"
"$out/bench"
