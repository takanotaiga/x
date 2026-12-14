#!/bin/sh
set -eu
dir=$1
mkdir -p "$dir"
flags="-std=c++20 -Wall -Wextra -Werror -pedantic -ffp-contract=off"
for source in smoke drive; do
    "${CXX:-c++}" $flags -O2 "$source.cpp" -o "$dir/$source"
done
"$dir/smoke"
