#!/bin/sh
# From nearest_neighbor/oneshot. Prepare verifies order, bounds and work; no timing.
set -eu
if [ "$#" != 2 ]; then echo 'usage: sh qmask_guard_once.sh prepare|run OUTPUT' >&2; exit 2; fi
mode=$1
out=$2
sha256sum -c qmask-freeze.sha256
sha256sum -c qmask-campaign.sha256
sha256sum -c qmask-holdout.sha256
sha256sum -c qmask-guard.sha256
sha256sum -c qmask-guard-run.sha256
case $mode in
prepare)
    mkdir -- "$out"
    flags='-std=c++20 -O3 -march=native -ffp-contract=off -Wall -Wextra -I.. -DXNN_STREAM8'
    {
        date -u '+prepare %Y-%m-%dT%H:%M:%SZ'
        grep -m1 'model name' /proc/cpuinfo
        echo 'cpu 0'
        g++ --version | head -n1
        echo "flags $flags"
        echo 'AVX2 translation unit adds -mno-avx512f'
    } > "$out/environment.txt"
    grep -qi 'Xeon.*Platinum 8573C' "$out/environment.txt"
    g++ -dumpfullversion | grep -q '^14\.2\.'
    grep -qw avx512f /proc/cpuinfo && grep -qw avx512vl /proc/cpuinfo && grep -qw avx2 /proc/cpuinfo || exit 2
    taskset -c 0 g++ $flags -mno-avx512f -c cross_kernel.cpp -o "$out/cross2.o"
    taskset -c 0 g++ $flags -c cross_kernel.cpp -o "$out/cross512.o"
    taskset -c 0 g++ $flags qmask_guard_once.cpp "$out/cross2.o" "$out/cross512.o" -o "$out/qmask_guard_once"
    if objdump -d -M intel "$out/cross2.o" | grep -Eq 'zmm|[ {]k[0-7]'; then
        echo 'unexpected 512-bit code in AVX2 object' >&2; exit 2
    fi
    objdump -d -M intel "$out/cross2.o" | grep -q ymm
    objdump -d -M intel "$out/cross512.o" | grep -q zmm
    objdump -d -M intel "$out/qmask_guard_once" | grep -q vpgatherdd
    (cd "$out"; taskset -c 0 ./qmask_guard_once --preflight > order.txt)
    python3 -B qmask_guard_once.py --preflight "$out"
    cp qmask-guard-run.sha256 "$out/source.sha256"
    (cd "$out"; sha256sum qmask_guard_once cross2.o cross512.o order.txt environment.txt bounds.csv work.csv > executable.sha256)
    ;;
run)
    cmp qmask-guard-run.sha256 "$out/source.sha256"
    python3 -B qmask_guard_once.py --preflight "$out"
    cd "$out"
    sha256sum -c executable.sha256
    (set -C; date -u '+%Y-%m-%dT%H:%M:%SZ' > started.txt)
    set +e
    timeout --signal=KILL 300s taskset -c 0 ./qmask_guard_once --campaign 2> error.txt
    rc=$?
    set -e
    date -u '+%Y-%m-%dT%H:%M:%SZ' > finished.txt
    echo "$rc" > status.txt
    if [ "$rc" != 0 ]; then echo 'Incomplete, unscored. Do not restart.' >&2; exit "$rc"; fi
    test ! -s error.txt
    sha256sum g[0-9].csv g10.csv g11.csv oracle.csv bounds.csv work.csv environment.txt started.txt finished.txt status.txt \
        executable.sha256 source.sha256 > evidence.sha256
    ;;
*) echo 'invalid action' >&2; exit 2;;
esac
