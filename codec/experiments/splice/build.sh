#!/bin/sh
set -eu
e=codec/experiments/splice
out=${1:?supply empty directory}
test -d "$out" && test ! -e "$out/splice.cpp"
sha256sum -c "$e/freeze.sha256"
patch -s -o "$out/splice.cpp" codec/xcodec.cpp < "$e/profile.patch"
flags="-std=c++20 -ffp-contract=off -Wall -Wextra -Werror -Wpedantic"
g++ $flags -O3 -march=native codec/xcodec.cpp -o "$out/stock"
g++ $flags -O3 -march=native -Icodec -I"$e" "$out/splice.cpp" -o "$out/splice"
g++ $flags -O2 -DXCODEC_PORTABLE -Icodec -I"$e" "$out/splice.cpp" -o "$out/portable"
g++ $flags -O1 -Icodec -I"$e" -I"$out" "$e/check.cpp" -o "$out/check"
