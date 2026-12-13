#!/bin/sh
# Run from this directory. Use fresh, pinned source checkouts built as in README.
set -eu
: "${HPIPM:?path to pinned HPIPM}" "${BLASFEO:?path to pinned BLASFEO}"
PY=${PY:-python3}
CXX=${CXX:-g++}
out=${1:-native-build}
mkdir "$out"
inc=$("$PY" -c 'from importlib.metadata import distribution; print(distribution("proxsuite").locate_file("cmeel.prefix/include"))')
osqp=$("$PY" -c 'from pathlib import Path; import osqp.ext_builtin as lib; assert not (lib.OSQP_USE_FLOAT or lib.OSQP_USE_LONG); print(Path(lib.__file__).resolve())')
printf '#define OSQP_ALGEBRA_BUILTIN\n' > "$out/osqp_configure.h"
compile() {
    "$CXX" -std=c++20 -O3 -march=native -ffp-contract=off -fPIC -DNDEBUG \
        -DEIGEN_DONT_PARALLELIZE -I"$out" -I"$HPIPM/include" -I"$BLASFEO/include" \
        -I"${osqp%/*}/codegen/codegen_src/inc/public" -I"$inc" -I"$inc/eigen3" \
        -I../.. -c "$1" -o "$out/$2.o"
}
compile ../lateral_adapter.cpp stock
compile native_dense.cpp dense
compile native_packet.cpp packet
compile native_prox.cpp prox
"$CXX" -shared -Wl,--exclude-libs,ALL -Wl,-z,defs -o "$out/native.so" \
    "$out/packet.o" "$out/stock.o" "$out/dense.o" "$out/prox.o" \
    "$HPIPM/lib/libhpipm.a" "$BLASFEO/lib/libblasfeo.a" "$osqp"
