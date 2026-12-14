#!/bin/sh
# Direct C++14 build of the pinned source archive. No intrinsics, external
# libraries or network lookups; generated headers stay inside the build dir.
set -eu
export LC_ALL=C
test "$(sha256sum "$1" | cut -d' ' -f1)" = cf00174652dc5c6b9064b2238cbefab2b60894edd5e97947165898c91a3f266f
mkdir "$2"
tmp=$(cd "$2" && pwd)
mkdir "$tmp/src" "$tmp/vvdec"
tar -xzf "$1" -C "$tmp/src" --strip-components=1
cd "$tmp/src"
sed 's/@VVDEC_USE_UNSTABLE_API@/0/g' include/vvdec/vvdec.h.in > "$tmp/vvdec/vvdec.h"
sed -e 's/${PROJECT_VERSION_MAJOR}/3/g' -e 's/${PROJECT_VERSION_MINOR}/3/g' \
    -e 's/${PROJECT_VERSION_PATCH}/0/g' source/Lib/vvdec/version.h.in > "$tmp/vvdec/version.h"
lib=source/Lib
g++ -O1 -DNDEBUG -std=c++14 -DVVDEC_SOURCE -I"$tmp" -Iinclude -I"$lib" \
  -I"$lib/vvdec" -I"$lib/DecoderLib" -I"$lib/CommonLib" -I"$lib/libmd5" \
  -I"$lib/CommonLib/x86" -I"$lib/CommonLib/arm" -isystem thirdparty \
  "$lib"/vvdec/*.cpp "$lib"/DecoderLib/*.cpp "$lib"/CommonLib/*.cpp \
  "$lib"/Utilities/*.cpp "$lib"/FilmGrain/FilmGrain.cpp \
  "$lib"/FilmGrain/FilmGrainImpl.cpp source/App/vvdecapp/*.cpp -pthread -o "$tmp/vvdecapp"
