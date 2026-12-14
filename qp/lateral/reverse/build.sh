#!/bin/sh
# Build original controls as in ../native/README.md before linking this packet.
set -eu
: "${HPIPM:?path to pinned HPIPM}" "${BLASFEO:?path to pinned BLASFEO}"
PY=${PY:-python3}
CXX=${CXX:-g++}
out=${1:?path to original native build}
osqp=$("$PY" -c 'import osqp.ext_builtin as o; assert not (o.OSQP_USE_FLOAT or o.OSQP_USE_LONG); print(o.__file__)')
"$CXX" -std=c++20 -O3 -march=native -ffp-contract=off -fPIC -DNDEBUG \
    -Wall -Wextra -Werror -pedantic -c packet.cpp -o "$out/reverse.o"
"$CXX" -shared -Wl,--exclude-libs,ALL -Wl,-z,defs -o "$out/reverse.so" \
    "$out/reverse.o" "$out/stock.o" "$out/dense.o" "$out/prox.o" \
    "$HPIPM/lib/libhpipm.a" "$BLASFEO/lib/libblasfeo.a" "$osqp"
