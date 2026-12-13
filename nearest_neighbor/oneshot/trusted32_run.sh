#!/bin/sh
# Optional one-host campaign. Use taskset to select one available CPU.
set -eu
test "$#" = 1 || { echo 'usage: sh trusted32_run.sh NEW_OUTPUT_DIR' >&2; exit 1; }
out=$1
python3 -c 'import os
if len(os.sched_getaffinity(0)) != 1:
    raise SystemExit("select exactly one logical CPU using taskset")
'
mkdir "$out"
g++ -std=c++20 -O3 -march=native -ffp-contract=off -Wall -Wextra trusted32.cpp -o trusted32
./trusted32
{
    grep Cpus_allowed_list /proc/self/status
    grep -m1 'model name' /proc/cpuinfo
    g++ --version
    sha256sum trusted32
} > "$out/host.txt"
for seed in 305711 681893 817049; do
    for n in 262144 1000003; do
        ./trusted32 "$n" 7 "$seed" > "$out/n${n}_s${seed}.csv"
    done
done
python3 -B trusted32_report.py --campaign "$out"/*.csv > "$out/summary.md"
cat "$out/summary.md"
