#!/usr/bin/env bash
# Build a private copy of the pinned baseline and the explicit opt-in patch.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
repo=${2:-$here}
base=1e60e358b3cddbad293d7208ba5c548ea2e33846
mkdir -p "$1"
out=$(cd "$1" && pwd)
d=$(mktemp -d)
trap 'rm -rf "$d"' EXIT
mkdir -p "$d/codec/experiments/ring-cdf"
for f in xcodec.cpp global_motion.h; do
    git -C "$repo" show "$base:codec/$f" > "$d/codec/$f"
done
cp "$here/ring.h" "$d/codec/experiments/ring-cdf/"
cd "$d"
cxx=${CXX:-g++}
"$cxx" -std=c++20 -O3 -ffp-contract=off codec/xcodec.cpp -o "$out/original"
git apply "$here/opt-in.patch"
"$cxx" -std=c++20 -O3 -ffp-contract=off codec/xcodec.cpp -o "$out/ring"
"$cxx" -std=c++20 -O2 -ffp-contract=off -DXCODEC_PORTABLE codec/xcodec.cpp -o "$out/portable"
"$cxx" -std=c++20 -O2 "$here/check_hist.cpp" -o "$out/check_hist"
"$out/check_hist"
python3 "$here/check_cli.py" "$out"
