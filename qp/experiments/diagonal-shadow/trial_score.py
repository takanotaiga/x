"""Reduce unfiltered CSV from trial_dev.cpp. Diagnostics on stderr."""
import csv
import math
import statistics
import sys
from collections import Counter, defaultdict

FAMILIES = ("links", "windows", "exposures", "dense", "chains", "rankbox", "separable")
SIZES = (96, 288)
METHODS = ("stock", "options", "trial")
METRICS = ("primal", "normal", "stationarity", "complement", "gap")
WORK = ("iterations", "row_visits", "row_changes", "gradient_products", "full_scans",
        "audits", "factors", "newton", "sweeps", "krylov", "interior", "admm", "split")


def require(condition, msg):
    if not condition:
        raise ValueError(msg)


def load(path):
    groups = defaultdict(list)
    with open(path, newline="") as f:
        for row in csv.DictReader(f):
            k = row["family"], int(row["n"]), row["method"]
            require(k[0] in FAMILIES and k[1] in SIZES and k[2] in METHODS, "extra key")
            for name in row:
                if name in ("family", "method"):
                    continue
                row[name] = float(row[name]) if name in METRICS else int(row[name])
            require(row["verified"] in (0, 1) and 0 <= row["status"] <= 5, "bad status")
            for name in ("attempted", "accepted", "fallback"):
                require(row[name] in (0, 1), "invalid flag")
            require(row["attempted"] == row["accepted"] + row["fallback"], "bad attempt")
            require(k[2] == "trial" or not row["attempted"], "non-trial attempt")
            if row["verified"]:
                require(not row["status"] and all(math.isfinite(row[x]) and
                        0 <= row[x] <= .000001000000001 for x in METRICS), "audit mismatch")
            for name in ("setup_ns", "solve_ns", "release_ns"):
                require(row[name] >= 0, "negative clock")
            row["total_ns"] = row["setup_ns"] + row["solve_ns"] + row["release_ns"]
            groups[k].append(row)
    return groups


def summarize(rows):
    require(sorted(r["rep"] for r in rows) == list(range(7)), "missing or duplicate sample")
    def fixed(k):
        v = {r[k] for r in rows}
        require(len(v) == 1, "non-deterministic " + k)
        return v.pop()

    result = {k: fixed(k) for k in ("family", "n", "m", "nnz_p", "nnz_a", "method")}
    result["statuses"] = ";".join(f"{k}:{v}" for k, v in sorted(
        Counter(r["status"] for r in rows).items()))
    for k in ("verified", "attempted", "accepted", "fallback"):
        result[k] = sum(r[k] for r in rows)
    for k in ("setup", "solve", "release", "total"):
        times = [r[k + "_ns"] for r in rows]
        result[k + "_p50_ns"] = statistics.median(times)
        if k in ("total", "solve"):
            result[k + "_p95_ns"] = max(times)
    for k in METRICS:
        # A returned non-solution has no usable residual.
        values = [r[k] for r in rows if r["status"] == 0]
        result["max_" + k] = f"{max(values):.5g}" if values else ""
    for k in WORK:
        result[k] = fixed(k)
    return result


def main():
    groups = load(sys.argv[1])
    output = []
    coverage_loss = False
    qualifying = []
    for family in FAMILIES:
        passed = True
        for size in SIZES:
            rows = [summarize(groups[family, size, m]) for m in METHODS]
            require(len({(r["m"], r["nnz_p"], r["nnz_a"]) for r in rows}) == 1, "inputs")
            controls = [r for r in rows[:2] if r["verified"] == 7]
            candidate = rows[2]
            coverage_loss |= candidate["verified"] < max(r["verified"] for r in rows[:2])
            times = ("solve_p50_ns", "total_p50_ns")
            for r in rows:
                r.update(control_solve="", control_total="", solve_x="", total_x="", signal="")
            qualify = bool(controls and candidate["verified"] == candidate["accepted"] == 7)
            for name, metric, threshold in zip(("solve", "total"), times, (1.50, 1.25)):
                if not controls or candidate["verified"] < 7:
                    continue
                control = min(controls, key=lambda r:r[metric])
                ratio = control[metric] / candidate[metric]
                candidate["control_" + name] = control["method"]
                candidate[name + "_x"] = f"{ratio:.4f}"
                qualify &= ratio >= threshold
            candidate["signal"] = int(qualify)
            passed &= qualify
            output.extend(rows)
        if passed and family != "separable":
            qualifying.append(family)
    writer = csv.DictWriter(sys.stdout, fieldnames=output[0].keys(), lineterminator="\n")
    writer.writeheader()
    writer.writerows(output)
    print("coverage_loss=", coverage_loss, "both_sizes=", qualifying,
          "local_signal=", not coverage_loss and len(qualifying) >= 2,
          "all_six=", not coverage_loss and len(qualifying) == 6, file=sys.stderr)


if __name__ == "__main__":
    main()
