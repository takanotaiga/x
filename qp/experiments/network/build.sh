#!/bin/sh
# See ../../lateral/native/README.md for the pinned dependencies.
set -eu
: "${HPIPM:?path to HPIPM}" "${BLASFEO:?path to BLASFEO}"
PY=${PY:-python3}
CXX=${CXX:-g++}
out=${1:?output directory}
mkdir -p "$out"
inc=$("$PY" -c 'from importlib.metadata import distribution; print(distribution("proxsuite").locate_file("cmeel.prefix/include"))')
osqp=$("$PY" -c 'import osqp.ext_builtin as o; assert not (o.OSQP_USE_FLOAT or o.OSQP_USE_LONG); print(o.__file__)')
printf '#define OSQP_ALGEBRA_BUILTIN\n' > "$out/osqp_configure.h"
compile() {
    "$CXX" -std=c++20 -O3 -march=native -ffp-contract=off -fPIC -DNDEBUG \
      -DEIGEN_DONT_PARALLELIZE -I"$out" -I"$HPIPM/include" -I"$BLASFEO/include" \
      -I"${osqp%/*}/codegen/codegen_src/inc/public" -I"$inc" -I"$inc/eigen3" \
      -c "$1.cpp" -o "$out/$1.o"
}
compile prox
compile controls
compile packet
"$CXX" -shared -Wl,--exclude-libs,ALL -Wl,-z,defs -o "$out/network.so" \
    "$out/packet.o" "$out/controls.o" "$out/prox.o" \
    "$HPIPM/lib/libhpipm.a" "$BLASFEO/lib/libblasfeo.a" "$osqp"
