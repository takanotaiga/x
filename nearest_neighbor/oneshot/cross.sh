#!/bin/sh
# One benchmark process, private per-ISA kernels and a shared input type.
# Requires native AVX-512F+VL and AVX2 on the same physical CPU.
set -eu
if ! grep -qw avx512f /proc/cpuinfo || ! grep -qw avx512vl /proc/cpuinfo ||
   ! grep -qw avx2 /proc/cpuinfo; then
    echo 'cross requires AVX2 and AVX-512F+VL on the same Linux host' >&2
    exit 1
fi
flags='-std=c++20 -O3 -Wall -Wextra -I..'
case "${1-}" in
    "") out=cross ;;
    --stream8) out=cross8; flags="$flags -DXNN_STREAM8" ;;
    *) echo 'usage: sh cross.sh [--stream8]' >&2; exit 2 ;;
esac
g++ $flags -march=native -mno-avx512f -c cross_kernel.cpp -o cross2.o
g++ $flags -march=native -c cross_kernel.cpp -o cross512.o
g++ $flags cross_main.cpp cross2.o cross512.o -o "$out"
if objdump -d -M intel cross2.o | grep -Eq 'zmm|[ {]k[0-7]'; then
    echo 'unexpected mask register or ZMM in AVX2 kernel' >&2
    exit 1
fi
objdump -d -M intel cross2.o | grep -q ymm
objdump -d -M intel cross512.o | grep -q zmm
./"$out"
