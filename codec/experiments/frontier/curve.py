"""Pareto filter and independent matched-quality integrals, no extrapolation."""
from bisect import bisect_left
from pathlib import Path
from math import exp, isfinite, log
import json
import sys

NAMES = ("container", "football", "waterfall")
XQ = (14, 22, 34, 50)
AV1 = (20, 32, 44, 56)
HEVC = (16, 24, 32, 40)
FAMILIES = {"stock": (5, 9, 11, 12, 13, 14), "frontier": (11, 12, 13, 14),
            "av1": (0,), "hevc": (0,)}
SCALES = {"stock": XQ, "frontier": XQ, "av1": AV1, "hevc": HEVC}
MIN_SPAN = {"psnr": 2., "ssim": .02}


def require(v):
    if not v:
        raise ValueError("invalid evidence or rate curve")


def table(rows, metric):
    # Lowest measured bytes at ties. Sweep high to low quality to remove
    # every point dominated by an equal or better, no-larger one.
    by_score = {}
    for r in rows:
        q, n = r[metric], r["bytes"]
        require(isfinite(q) and n > 0)
        by_score[q] = min(by_score.get(q, n), n)
    frontier = []
    for q, n in sorted(by_score.items(), reverse=True):
        if not frontier or n < frontier[-1][1]:
            frontier.append((q, n))
    return frontier[::-1]


def value(curve, x):
    require(curve[0][0] <= x <= curve[-1][0])
    i = bisect_left(curve, (x,))
    q, n = curve[i]
    if x == q:
        return log(n)
    p, m = curve[i-1]
    return log(m)+(x-p)/(q-p)*log(n/m)


def measure(sets, metric):
    curves = {k: table(v, metric) for k, v in sets.items()}
    lo = max(c[0][0] for c in curves.values())
    hi = min(c[-1][0] for c in curves.values())
    result = {"range": [lo, hi], "eligible": False, "advance": False,
              "counts": {k: len(c) for k, c in curves.items()}}
    if hi-lo < MIN_SPAN[metric] or min(map(len, curves.values())) < 3:
        return result
    knots = sorted({lo, hi, *(q for c in curves.values() for q, _ in c if lo < q < hi)})
    # Within a common segment each external curve is linear in ln(bytes).
    # Explicitly split at any interior crossing before integrating the min.
    diff = lambda q: value(curves["av1"], q)-value(curves["hevc"], q)
    cuts = []
    for a, b in zip(knots, knots[1:]):
        x, y = diff(a), diff(b)
        if x*y < 0:
            cuts.append(a+(b-a)*x/(x-y))
    knots = sorted(set(knots+cuts))
    rates = {k: [value(c, q) for q in knots] for k, c in curves.items()}
    rates["external"] = list(map(min, rates["av1"], rates["hevc"]))
    def mean_log(y):
        return sum((b-a)*(p+r)/2 for a, b, p, r in zip(knots, knots[1:], y, y[1:]))/(hi-lo)
    loss = {k: mean_log(v) for k, v in rates.items()}
    ratios = {k: exp(loss["frontier"]-v) for k, v in loss.items() if k != "frontier"}
    result.update(eligible=True, ratio=ratios, advance=ratios["stock"] <= .92 and ratios["external"] <= .90)
    return result


def evaluate(data):
    require(tuple(v["source"]["name"] for v in data) == NAMES)
    results = {}
    for clip in data:
        ident = clip["source"]
        check = clip["exact"]
        require(check["original"] == check["native"] == check["portable"] == ident["sha256"])
        require(check["stock"] == check["patched"] and check["bytes"] > 16)
        require(len(clip["points"]) == sum(len(SCALES[k])*len(v) for k, v in FAMILIES.items()))
        sets = {}
        for name, versions in FAMILIES.items():
            rows = [r for r in clip["points"] if r["family"] == name]
            require(sorted((r["q"],r["gal"]) for r in rows) ==
                    [(q,v) for q in SCALES[name] for v in versions])
            for row in rows:
                require(0 < row["ssim"] <= 1 and row["psnr"] > 0)
                require(len(row["decoded"]) == len(row["stream"]) == 64)
                if name == "frontier":
                    require(row["portable"] == row["decoded"])
                if row["gal"] in (13,14):
                    src, = [s for s in rows if s["gal"] == row["gal"]-2 and s["q"] == row["q"]]
                    require(src["stream"] == row["unpacked"] and src["decoded"] == row["decoded"])
            sets[name] = rows
        results[ident["name"]] = {m: measure(sets, m) for m in MIN_SPAN}
    return {"advance": all(r["advance"] for s in results.values() for r in s.values()), "clips": results}


if __name__ == "__main__":
    path = Path(sys.argv[1]) if len(sys.argv)>1 else Path(__file__).with_name("evidence.json")
    result = evaluate(json.loads(path.read_text())["clips"])
    print(json.dumps(result, indent=2, allow_nan=False))
