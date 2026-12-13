#!/usr/bin/env python3
"""Reprice a frozen GAL14 support-map diagnostic. No private input is needed."""
import hashlib
from pathlib import Path
import json
import math
import sys

HERE = Path(__file__).resolve().parent
KEYS = ("structure", "restoration", "present_dc", "ac_position", "level", "sign")
FROZEN = "8a94dfe1ba36805e911cb9077e5d7afb6adf51adbf4365255cbbb96a1fd7da5d"


def require(ok, why):
    if not ok:
        raise ValueError(why)


def read(name):
    return json.loads((HERE / name).read_text())


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def run(path):
    protocol = read("protocol.json")
    reference = read("run.json")
    require(sha(HERE/"protocol.json") == FROZEN, "changed protocol")
    require(sha(HERE/"meter.patch") == reference["patch"], "changed patch")
    require(reference["display"] == protocol["decoded_sha256"], "raw identity")
    if path == HERE/"stats.txt":
        require(sha(path) == reference["stats"], "changed trace summary")
    rows = [line.split() for line in path.read_text().splitlines()]
    layer = {}
    tables = {}
    for row in rows:
        if row[0] == "layer":
            key = int(row[1])
            require(key not in layer and len(row) == 18, "tier")
            layer[key] = dict(groups=int(row[2]), forced=int(row[3]), free=float(row[4]),
                              kt=float(row[5]), symbols=list(map(int, row[6::2])),
                              bits=list(map(float, row[7::2])))
        else:
            require(row[0] == "context" and len(row) == 21, "histogram")
            key = tuple(map(int, row[1:5]))
            counts = list(map(int, row[5:]))
            require(key not in tables and key[0] in range(4) and key[-1] in (0,1)
                    and min(counts) >= 0 and sum(counts)>0, "invalid context")
            tables[key] = counts
    require(set(layer) == set(range(4)), "missing layer")
    for i, obs in layer.items():
        hist = [row for key, row in tables.items() if key[0] == i]
        require(sum(map(sum, hist)) == obs["groups"], "map count")
        require(0 <= obs["forced"] <= obs["symbols"][3] and
                0 <= obs["free"] <= obs["bits"][3], "bogus omission")
        # KT is exchangeable within each context. Verify the sequential
        # coder from unordered counts by its Dirichlet marginal likelihood.
        kt = 0.
        entropy = 0.
        for freq in hist:
            n = sum(freq)
            kt += math.lgamma(n+8)-math.lgamma(8)
            kt -= sum(math.lgamma(v+.5)-math.lgamma(.5) for v in freq)
            entropy += sum(v*math.log2(n/v) for v in freq if v)
        require(math.isclose(kt/math.log(2), obs["kt"], abs_tol=1e-5), "KT normalization")
        obs["fitted"] = entropy

    total = 8*protocol["bytes"]
    masses = {name: sum(r["bits"][j] for r in layer.values()) for j,name in enumerate(KEYS)}
    masses["outside_picture_bins"] = total - sum(masses.values())
    require(0 < masses["outside_picture_bins"] < total, "unaccounted length")
    summ = lambda key: sum(r[key] for r in layer.values())
    groups, free = summ("groups"), summ("free")
    charges = {"free": 0., "fixed": 4.*groups, "empirical": summ("fitted"), "kt": summ("kt")}
    offsets = {key: dict(side_bits=round(v,5), change_bytes=round((v-free)/8,5),
                         change_pct=round(100*(v-free)/total,6)) for key,v in charges.items()}
    return dict(total_bytes=protocol["bytes"], contexts=len(tables), coded_groups=groups,
                forced_symbols=summ("forced"), omitted_bits=round(free,5),
                families={k: dict(bits=round(v,5), pct=round(v/total*100,6)) for k,v in masses.items()},
                layers={str(i): dict(groups=r["groups"], forced=r["forced"], omitted_bits=round(r["free"],5),
                                     estimated_kt_bits=round(r["kt"],5), fitted_bits=round(r["fitted"],5))
                        for i,r in layer.items()}, charges=offsets,
                passed=all(free-charges[k] >= total*.03 for k in ("empirical","kt")))


if __name__ == "__main__":
    if sys.argv[1:] in ([], ["--print"]):
        report = run(HERE/"stats.txt")
        if sys.argv[1:]:
            print(json.dumps(report, indent=2))
        else:
            require(report == read("results.json"), "changed reported totals")
            print("Support-map trace totals, fitted entropy, causal KT and charged comparisons verified")
    elif len(sys.argv) == 2:
        require(run(Path(sys.argv[1])) == read("results.json"), "different replay results")
        print("Replay totals match")
    else:
        raise SystemExit("usage: python3 check.py [--print | PATH_TO_REPLAY_STATS]")

