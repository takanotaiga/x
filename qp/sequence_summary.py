"""Summarize native time per call, per update period and per entire sequence."""
from collections import Counter, defaultdict
import csv
from statistics import median
import sys


def summary(stream):
    pairs = defaultdict(lambda: defaultdict(dict))
    rejected = Counter()
    for row in csv.DictReader(stream):
        name, n, solver, phase = (row[k] for k in ("case","n","solver","phase"))
        assert phase in ("cold","warm") and int(row["total"]) == (2 if phase=="cold" else 10)
        record = pairs[name,int(n)][solver]
        assert phase not in record
        if row["status"]=="solved" and row["passed"]==row["total"]:
            record[phase] = row
        else:
            record[phase] = None
            reason = row["status"]
            if reason=="solved":
                reason = "+".join(k for k in ("primal","dual","complementarity","relative_gap")
                                  if float(row[k])>1e-6) or "rounded"
            rejected[solver,phase,reason] += 1

    def time(entry, metric):
        cold, warm = entry["cold"],entry["warm"]
        if metric=="complete":
            # Exactly two repetitions: both medians are arithmetic means,
            # so their sum is the mean time for a whole sequence.
            return None if not (cold and warm) else sum(float(e["phase_sum_us"]) for e in (cold,warm))
        which, key = metric.split(".")
        return float(entry[which][key]) if entry[which] else None

    for metric in ("cold.setup_us","cold.solve_update_us","cold.native_us",
                   "warm.native_us","warm.phase_sum_us","warm.slowest_us","complete"):
        by_ref = defaultdict(list)
        measured = defaultdict(list)
        print(metric)
        for (name,n),group in pairs.items():
            values = {k:time(e,metric) for k,e in group.items()}
            ext = [(v,k) for k,v in values.items() if k not in ("prior","xqp") and v is not None]
            x,prev = values["xqp"],values["prior"]
            if x is None:
                print("unverified:",name,n)
                continue
            measured["xqp"].append(x)
            def ratio(tag,value):
                if value is None:
                    return "n/a"
                by_ref[tag].append(value/x)
                measured[tag].append(value)
                return f"{value/x:.3f}"
            a = ratio("prior",prev)
            best,solver = min(ext,default=(None,"n/a"))
            b = ratio("external",best)
            print(f"{name}-{n}: x={x:.3f} us, prior/x={a}, external/x={b} ({solver})")
        for tag,arr in by_ref.items():
            print(tag,len(arr),sum(v>1 for v in arr),"wins, median ratio",round(median(arr),3))
        print("medians (us)",{k:round(median(v),3) for k,v in measured.items()})
    print("Ineligible phases:",dict(sorted(rejected.items())))


if __name__=="__main__":
    summary(sys.stdin)
