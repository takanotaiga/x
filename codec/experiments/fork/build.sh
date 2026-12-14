#!/bin/sh
# Run from the repository root at the pinned codec base.
set -eu
out=$1
exp=codec/experiments/fork
test -d "$out" && test ! -e "$out/xcodec.cpp"
sha256sum -c "$exp/freeze.sha256"
patch -s -o "$out/xcodec.cpp" codec/xcodec.cpp < "$exp/opt-in.patch"
flags="-std=c++20 -ffp-contract=off -Wall -Wextra -Wpedantic -Werror"
g++ $flags -O3 -march=native codec/xcodec.cpp -o "$out/stock"
g++ $flags -O3 -march=native -Icodec "$out/xcodec.cpp" -o "$out/fork-final"
g++ $flags -O2 -DXCODEC_PORTABLE -Icodec "$out/xcodec.cpp" -o "$out/portable"
g++ $flags -O2 -I"$out" -Icodec "$exp/check_fork.cpp" -o "$out/check-fork"
"$out/check-fork"
python3 -B "$exp/test_cli.py" "$out/stock" "$out/fork-final" "$out/portable"
