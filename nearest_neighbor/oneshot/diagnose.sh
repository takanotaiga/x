#!/bin/sh
# Build the exact same paired cross-ISA objects as the stream8 campaign,
# then link a separate optional diagnostic driver.
set -eu
grep -qw bmi2 /proc/cpuinfo
grep -qw avx512bw /proc/cpuinfo
sh cross.sh --stream8
g++ -std=c++20 -I.. -O3 -march=native -DXNN_STREAM8 -Wall -Wextra \
    diagnose.cpp cross2.o cross512.o -o diagnose
./diagnose
