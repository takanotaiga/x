#!/usr/bin/env bash
# Linux. CPU may be overridden for reproductions; original used CPU 4.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
cpu=${CPU:-4}
ulimit -v 4194304
(cd "$here" && sha256sum -c freeze.sha256)
python3 - "$cpu" <<'PY'
from pathlib import Path
import sys
import time

def counts():
    row = next(line for line in Path("/proc/stat").read_text().splitlines()
               if line.split()[0] == "cpu"+sys.argv[1])
    xs = [int(x) for x in row.split()[1:9]]
    return xs[3], sum(xs)

idle, total = counts()
time.sleep(2)
idle2, total2 = counts()
if total2 <= total or idle2-idle < 0.90*(total2-total):
    raise SystemExit("Selected CPU busy; no samples collected.")
PY
exec taskset -c "$cpu" nice -n 19 timeout --kill-after=3s 295s \
    python3 -B "$here/screen.py" "$@"
