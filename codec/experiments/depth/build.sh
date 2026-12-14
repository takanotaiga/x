#!/bin/sh
set -eu
e=codec/experiments/depth
out=${1:?supply an empty directory}
test -d "$out" && test ! -e "$out/stock"
sha256sum -c "$e/freeze.sha256"
g++ -std=c++20 -O3 -march=native -ffp-contract=off -Wall -Wextra -Wpedantic -Werror codec/xcodec.cpp -o "$out/stock"
