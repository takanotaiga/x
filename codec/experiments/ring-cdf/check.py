#!/usr/bin/env python3
"""Check committed evidence without rerunning an encode or trusting its summary."""
import hashlib
import json
from pathlib import Path
import math

from stimulus import W, H, FRAMES, FAMILIES, scene


def require(condition):
    if not condition:
        raise RuntimeError("inconsistent evidence")


def digest(data):
    return hashlib.sha256(data).hexdigest()


base = Path(__file__).resolve().parent
for line in (base / "freeze.sha256").read_text().splitlines():
    expected, name = line.split()
    require(Path(name).name == name and digest((base / name).read_bytes()) == expected)
seeds = json.loads((base / "seeds.json").read_text())
require(len(set(seeds)) == len(seeds) == 2)
report = json.loads((base / "results.json").read_text())
rows, summary = report["cases"], report["summary"]
require([(r["seed"], r["family"]) for r in rows] == [(s, f) for s in seeds for f in FAMILIES])
n = len(rows)
totals = dict.fromkeys("MBRS", 0)
wins = dict.fromkeys(FAMILIES, 0)
selected = 0
for row in rows:
    source = scene(row["family"], int(row["seed"]))
    require(row["input_sha256"] == digest(source))
    require(row["input_bytes"] == len(source) == W*H*3*FRAMES//2)
    require(row["portable_R_exact"] is True and row["patched_M_identical"] is True)
    require(row["M"]["profile"] == 7 and row["R"]["profile"] == 240)
    require(row["B"]["profile"] in (1, 2, 4, 7, 10))
    require(row["B"]["bytes"] <= row["M"]["bytes"])
    for name in totals:
        item = row[name]
        require(item["decoded_sha256"] == digest(source))
        require(len(bytes.fromhex(item["sha256"])) == 32)
        payload = item["payload_bytes"]
        require(len(payload) == FRAMES and min(payload) >= 5)
        require(16 + 8*FRAMES + sum(payload) == item["bytes"])
        totals[name] += item["bytes"]
    better = row["R"]["bytes"] < row["B"]["bytes"]
    require(row["S"] == row["R" if better else "B"])
    wins[row["family"]] += better
    selected += better
require(summary["total_bytes"] == totals)
require(summary["safe_picked_R"] == selected)
won = [f for f, count in wins.items() if count == 2]
require(won == summary["wins_both_seeds_vs_both"])
passed = len(won) >= 3
for ctrl in ("M", "B"):
    ratios = [row["R"]["bytes"]/row[ctrl]["bytes"] for row in rows]
    gain = 100*(1-math.exp(math.fsum(map(math.log, ratios))/n))
    worst = 100*(max(ratios)-1)
    require(abs(summary["uncapped_geomean_saving_pct"][ctrl]-gain) < 1e-9)
    require(abs(summary["uncapped_worst_change_pct"][ctrl]-worst) < 1e-9)
    passed &= gain >= 2-1e-12 and worst <= 2+1e-12
require(summary["pass"] == passed)
print(f"{n} synthetic rows consistent. Advancement gate: {'pass' if passed else 'fail'}.")
