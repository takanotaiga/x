#!/bin/sh
# Run from the repository root; generate an isolated experimental CLI.
set -eu
out=${1:?supply an empty build directory}
exp=codec/experiments/frontier
test -d "$out" && test ! -e "$out/xcodec.cpp"
sha256sum -c "$exp/freeze.sha256"
patch -s -o "$out/xcodec.cpp" codec/xcodec.cpp < "$exp/opt-in.patch"
flags="-std=c++20 -ffp-contract=off"
g++ $flags -O3 -march=native codec/xcodec.cpp -o "$out/stock"
g++ $flags -O2 -DXCODEC_PORTABLE codec/xcodec.cpp -o "$out/portable"
g++ $flags -O3 -march=native -Wall -Wextra -Wpedantic -Werror -Icodec -I"$exp" "$out/xcodec.cpp" -o "$out/frontier"
g++ $flags -O2 -I"$out" -I"$exp" -Icodec "$exp/check.cpp" -o "$out/check"
"$out/check"
python3 -B codec/test_codec.py "$out/frontier"
python3 -B codec/test_legacy.py "$out/frontier"
