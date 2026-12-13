#!/usr/bin/env python3
"""Inspect the emitted no-survivor path, not hardware counters.

This recognizes the specific GCC/binutils loop shape seen on the test host.
Abort rather than silently counting different paths on another compiler.
"""
from collections import Counter
from pathlib import Path
import hashlib
import re
import subprocess
import sys

binary = Path(sys.argv[1] if len(sys.argv) > 1 else "./diagnose")
output = subprocess.check_output(
    ["objdump", "-d", "-M", "intel", "-C", "--no-show-raw-insn", str(binary)], text=True)
symbols = {"stream8": "::window<false, 4u, 128u, false, 8u>",
           "dual16": "::diagnostic::pass<true, false, 8u, 128u>"}
bodies = {name: {} for name in symbols}
body = None
for line in output.splitlines():
    if re.match(r"^[0-9a-f]+ <", line):
        body = None
        for key, pattern in symbols.items():
            if pattern in line and ".cold" not in line:
                body = bodies[key]
    elif body is not None:
        m = re.match(r"^\s*([0-9a-f]+):\s+(\w+)\s*(.*)$", line)
        if m:
            addr, op, args = m.groups()
            body[int(addr, 16)] = (op, args)

print("SHA256:", hashlib.sha256(binary.read_bytes()).hexdigest())
for key, instructions in bodies.items():
    # GCC emits a separate 12-hint block, then branches back to the
    # group predicate. Count from there through the no-survivor branch.
    values = list(instructions.values())
    targets = [int(args.split()[0], 16) for i, (op, args) in enumerate(values)
               if i >= 12 and op == "jmp" and
               all(v[0] == "prefetcht0" for v in values[i-12:i])]
    if len(targets) != 1:
        raise SystemExit(f"{key}: different loop shape; inspect manually")
    start = targets[0]
    counts = Counter()
    for addr, (op, args) in instructions.items():
        if addr < start:
            continue
        counts[op] += 1
        if op in ("je", "jz") and int(args.split()[0], 16) < start:
            break
    else:
        raise SystemExit(f"{key}: missing common branch; inspect manually")
    if counts["vmovdqu8"] != 12 or sum(n for op,n in counts.items() if op.startswith("vpcmp")) != 12:
        raise SystemExit(f"{key}: unexpected loads/comparisons; inspect manually")
    print(f"{key} {start:x}..{addr:x} inclusive: {sum(counts.values())} static instructions")
    print(" ".join(f"{op}={n}" for op, n in sorted(counts.items())))
