#!/bin/sh
set -eu
e=codec/experiments/shelf
out=${1:?supply empty directory}
test -d "$out" && test ! -e "$out/shelf.cpp"
sha256sum -c "$e/freeze.sha256"
patch -s -o "$out/shelf.cpp" codec/xcodec.cpp < "$e/profile.patch"
flags="-std=c++20 -ffp-contract=off -Wall -Wextra -Werror -Wpedantic"
g++ $flags -O3 -march=native codec/xcodec.cpp -o "$out/stock"
g++ $flags -O3 -march=native -Icodec -I"$e" "$out/shelf.cpp" -o "$out/shelf"
g++ $flags -O2 -DXCODEC_PORTABLE -Icodec -I"$e" "$out/shelf.cpp" -o "$out/portable"
