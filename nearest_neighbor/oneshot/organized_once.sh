#!/bin/sh
# One CPU, one bounded attempt per prepared directory. No warmup calls.
set -eu
if [ "$#" != 2 ]; then echo 'usage: sh organized_once.sh prepare|run OUTPUT' >&2; exit 2; fi
mode=$1
out=$2
sha256sum -c organized-freeze.sha256
case $mode in
prepare)
    mkdir -- "$out"
    flags='-std=c++20 -O3 -Wall -Wextra -Werror -ffp-contract=off -I.. -march=native'
    {
        date -u '+prepare %Y-%m-%dT%H:%M:%SZ'
        grep -m1 'model name' /proc/cpuinfo
        echo "cpu 0"
        g++ --version | head -n1
        echo "flags $flags"
        echo 'AVX2 translation unit adds -mno-avx512f'
    } >"$out/environment.txt"
    grep -qw avx512f /proc/cpuinfo && grep -qw avx512vl /proc/cpuinfo && grep -qw avx2 /proc/cpuinfo || exit 2
    taskset -c 0 g++ $flags -mno-avx512f -c cross_kernel.cpp -o "$out/cross2.o"
    taskset -c 0 g++ $flags -c cross_kernel.cpp -o "$out/cross512.o"
    taskset -c 0 g++ $flags organized_once.cpp "$out/cross2.o" "$out/cross512.o" -o "$out/organized_once"
    if objdump -d -M intel "$out/cross2.o" | grep -Eq 'zmm|[ {]k[0-7]'; then
        echo 'unexpected 512-bit code in AVX2 object' >&2; exit 2
    fi
    objdump -d -M intel "$out/cross2.o" | grep -q ymm
    objdump -d -M intel "$out/cross512.o" | grep -q zmm
    cp organized-freeze.sha256 "$out/source.sha256"
    (cd "$out"; sha256sum organized_once cross2.o cross512.o > executable.sha256)
    ;;
run)
    cmp organized-freeze.sha256 "$out/source.sha256"
    cd "$out"
    sha256sum -c executable.sha256
    (set -C; date -u '+%Y-%m-%dT%H:%M:%SZ' > started.txt)
    set +e
    timeout --signal=KILL 300s taskset -c 0 ./organized_once > calls.txt 2> error.txt
    rc=$?
    set -e
    date -u '+%Y-%m-%dT%H:%M:%SZ' > finished.txt
    echo "$rc" > status.txt
    sha256sum calls.txt environment.txt started.txt finished.txt status.txt executable.sha256 source.sha256 > evidence.sha256
    if [ "$rc" != 0 ]; then echo 'Incomplete, unscored. Do not restart.' >&2; exit "$rc"; fi
    ;;
*) echo 'invalid action' >&2; exit 2;;
esac
