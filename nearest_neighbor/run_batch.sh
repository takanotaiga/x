#!/usr/bin/env bash
# First build the runner as described in BATCH.md, then:
#   CPU=4 bash run_batch.sh ./nn-batch > results/batch.csv
set -euo pipefail
run=("${1:-./nn-batch}")
if [[ -n ${CPU:-} ]]; then run=(taskset -c "$CPU" "${run[@]}"); fi
first=1
record() {
    if [[ $first -eq 1 ]]; then
        "${run[@]}" "$@"
        first=0
    else
        "${run[@]}" "$@" | tail -n +2
    fi
}
for n in 65536 262144; do
    for seed in 937 1009 2041; do
        record "$n" 32768 5 "$seed"
    done
    record "$n" 32768 5 937 off
    record "$n" 32768 5 937 skew30
done
