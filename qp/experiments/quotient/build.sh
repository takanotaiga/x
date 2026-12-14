#!/bin/sh
set -eu
out=${1:?output directory}
mkdir -p "$out"
cxx=${CXX:-c++}
flags="-std=c++20 -O2 -ffp-contract=off -Wall -Wextra -Werror -pedantic"
"$cxx" $flags smoke.cpp -o "$out/smoke"
"$out/smoke"
"$cxx" $flags -fPIC -shared drive.cpp -o "$out/compare.so"
