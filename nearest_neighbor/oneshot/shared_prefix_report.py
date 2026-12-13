#!/usr/bin/env python3
"""Compare logical first-answer work, not CPU times or retired operations."""
import csv
from statistics import median
from collections import defaultdict
import sys

with open(sys.argv[1], encoding="utf-8") as source:
    groups = defaultdict(dict)
    for row in csv.DictReader(source):
        r = {k: int(v) if k != "distribution" else v for k, v in row.items()}
        g = groups[(r["threads"], r["n"], r["distribution"])]
        key = r["seed"], r["trial"]
        if (key in g or not 0 <= r["id"] < r["n"] or not 0 <= r["d2"] or
                not 0 < r["shared"] <= r["local"] <= r["n"] or
                not 0 <= r["updates_shared"] <= r["updates_local"]):
            raise ValueError("bad count or duplicate")
        g[key] = r
expected = {(p, n, law) for p in (2, 4) for n in (262144, 1000003)
            for law in ("uniform", "clustered", "skew")}
if set(groups) != expected:
    raise ValueError("missing group")

print("| P | N | law | full local | full shared | saved | saved % | max saved | fewer updates | strict |")
print("|--:|--:|:--|--:|--:|--:|--:|--:|--:|--:|")
for (p, n, law), g in sorted(groups.items()):
    if set(g) != {(s, r) for s in (678983, 924181, 415843) for r in range(7)}:
        raise ValueError("unmatched seed or trial")
    a = [r["local"] for r in g.values()]
    b = [r["shared"] for r in g.values()]
    d = [x-y for x, y in zip(a, b)]
    rel = [1-y/x for x, y in zip(a, b)]
    updates = [r["updates_local"]-r["updates_shared"] for r in g.values()]
    print(f"| {p} | {n} | {law} | {median(a)} | {median(b)} | {median(d)} | "
          f"{median(rel):.1%} | {max(d)} | {median(updates)} | {sum(x>0 for x in d)}/{len(d)} |")
