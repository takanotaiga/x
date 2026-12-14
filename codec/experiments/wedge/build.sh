#!/bin/sh
set -eu
e=codec/experiments/wedge
out=${1:?supply an empty directory}
test -d "$out" && test ! -e "$out/meter.cpp"
sha256sum -c "$e/freeze.sha256"
patch -s -o "$out/meter.cpp" codec/xcodec.cpp < "$e/meter.patch"
flags="-std=c++20 -O3 -march=native -ffp-contract=off"
g++ $flags -Icodec -I"$e" -Wall -Wextra -Wpedantic -Werror "$out/meter.cpp" -o "$out/meter"
g++ $flags codec/xcodec.cpp -o "$out/stock"
