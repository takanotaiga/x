#!/bin/sh
# Optional hosted campaign. Select P CPUs in the caller's affinity mask.
set -eu
if [ "$#" -ne 2 ]; then
    echo 'usage: sh parallel_run.sh 2|4 NEW_OUTPUT_DIR' >&2
    exit 1
fi
p=$1
out=$2
case "$p" in 2|4) ;; *) echo 'expected 2 or 4' >&2; exit 1 ;; esac
python3 -c 'import os,sys
cpus=sorted(os.sched_getaffinity(0))
if len(cpus)!=int(sys.argv[1]):
    raise SystemExit(f"select exactly {sys.argv[1]} logical CPUs, got {cpus}")
' "$p"
mkdir "$out"
{
    grep Cpus_allowed_list /proc/self/status
    grep -m1 'model name' /proc/cpuinfo
    g++ --version
    lscpu -e=CPU,CORE,SOCKET || echo "CPU topology not exposed"
    sha256sum ./parallel
} > "$out/host.txt"
for seed in 678983 924181 415843; do
    for n in 262144 1000003; do
        for mode in launch pool; do
            ./parallel "$mode" "$p" "$n" 7 "$seed" > "$out/${mode}_${n}_${seed}.csv"
        done
    done
done
python3 -B parallel_report.py --campaign "$out"/*.csv > "$out/summary.md"
cat "$out/summary.md"
