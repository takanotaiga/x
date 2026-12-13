"""T1 aggregate checks, matched-rate integrations and both preregistered gates."""
import argparse
import json
import math
from pathlib import Path
from verify import FRAME, FROZEN, HERE, PLAN, need, sha


def checked(point):
    need(point["bytes"] > 0 and 0 < point["sse"] <= 255**2*9*FRAME and
         0 < point["ssim"] <= 1, "invalid size or metric")
    expected = 10*math.log10(255**2*FRAME*9/point["sse"])
    need(math.isclose(expected, point["psnr"], abs_tol=1e-10), "mismatched PSNR")
    return point


def comparison(control, candidate, metric, threshold):
    curves = [[(p[metric], math.log(p["bytes"])) for p in reversed(series)]
              for series in (control, candidate)]
    if not all(x < u and y < v for c in curves for (x, y), (u, v) in zip(c, c[1:])):
        return {"pass": False, "reason": "not strictly monotone"}
    lo, hi = max(c[0][0] for c in curves), min(c[-1][0] for c in curves)
    if hi-lo+1e-12 < {"psnr": .5, "ssim": .002}[metric]:
        return {"pass": False, "reason": "insufficient overlap", "interval": [lo, hi]}

    def integral(c):
        total = 0
        for (x, a), (y, b) in zip(c, c[1:]):
            left, right = max(lo, x), min(hi, y)
            if left < right:
                # Exact area of a linear function through its midpoint.
                total += (right-left)*(a+((right+left)/2-x)*(b-a)/(y-x))
        return total

    change = 100*math.expm1((integral(curves[1])-integral(curves[0]))/(hi-lo))
    return {"interval": [lo, hi], "rate_change_percent": change, "pass": change <= -threshold}


def derive(data):
    need(sha(HERE/'protocol.json') == FROZEN == data["protocol"], "protocol mismatch")
    result = {}
    passed = True
    need(set(data["points"]) == {c+str(q) for c in "AB" for q in (20, 24, 28)}, "scope")
    for clip, target in (("A", 10), ("B", 5)):
        original, reset, chosen, masks = [], [], [], []
        for q in (20, 24, 28):
            point = data["points"][clip+str(q)]
            original.append(checked(point["original"]))
            arms = point["alternatives"]
            need(len(arms) == 4, "missing option")
            for i, arm in enumerate(arms):
                checked(arm)
                need(arm["mask"] == i and arm["header_bytes"] == 28 and
                     arm["anchor_bytes"] == arms[0]["anchor_bytes"] and
                     arm["packets"] == 18-2*((i & 1)+(i >> 1)), "framing or tree")
                for j in range(2):
                    ref = arms[i & (1 << j)]
                    need(arm["window_bytes"][j] == ref["window_bytes"][j], "window mismatch")
                size = 28+arm["anchor_bytes"]+sum(arm["window_bytes"])+arm["display_bytes"]
                need(size == arm["bytes"], "incomplete file size")
            winner = min(range(4), key=lambda i: arms[i]["sse"]+
                         8*arms[i]["bytes"]*.105*(20*q)**2/256)
            need(winner == point["selected"], "changed selection")
            reset.append(arms[0])
            chosen.append(arms[winner])
            masks.append(winner)
        out = {"selected_masks": masks, "required_saving_percent": target}
        for label, baseline in (("untouched", original), ("reset", reset)):
            out[label] = {}
            for metric in ("psnr", "ssim"):
                row = comparison(baseline, chosen, metric, target)
                out[label][metric] = row
                passed = passed and row["pass"]
        result[clip] = out
    return dict(clips=result, gate_pass=passed)


def compare(a, b):
    if isinstance(a, dict):
        need(a.keys() == b.keys(), "fields changed")
        for key in a:
            compare(a[key], b[key])
    elif isinstance(a, float):
        need(math.isclose(a, b, abs_tol=1e-8, rel_tol=1e-9), "score changed")
    elif isinstance(a, list):
        need(len(a) == len(b), "length changed")
        for x, y in zip(a, b):
            compare(x, y)
    else:
        need(a == b, "decision changed")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("measurements", type=Path, nargs="?", default=HERE/"observations.json")
    parser.add_argument("--print", action="store_true")
    args = parser.parse_args()
    result = derive(json.loads(args.measurements.read_text()))
    if args.print:
        print(json.dumps(result, indent=2))
    else:
        compare(result, json.loads((HERE/'results.json').read_text()))
        print("T1: 6 original, 24 alternative byte budgets, selections and gates verified.")
