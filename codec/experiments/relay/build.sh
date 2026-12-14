#!/bin/sh
set -eu
e=codec/experiments/relay
out=${1:?supply empty directory}
test -d "$out" && test ! -e "$out/meter.cpp"
sha256sum -c "$e/freeze.sha256"
patch -s -o "$out/meter.cpp" codec/xcodec.cpp < "$e/meter.patch"
flags="-std=c++20 -ffp-contract=off -Wall -Wextra -Werror -Wpedantic"
g++ $flags -O3 -march=native codec/xcodec.cpp -o "$out/stock"
g++ $flags -O3 -march=native -Icodec -I"$e" "$out/meter.cpp" -o "$out/meter"
g++ $flags -O2 -DXCODEC_PORTABLE -Icodec -I"$e" "$out/meter.cpp" -o "$out/portable"
