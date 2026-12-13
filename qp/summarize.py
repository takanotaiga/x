"""Reduce compare.py JSONL to a compact table. Never score failed pairs."""
import csv
import json
import sys
from collections import defaultdict
from statistics import median

FIELDS = ["case","n","m","seed","phase","solver","passed","total",
          "setup_us","solve_update_us","native_us","binding_us"]
GATES = ["primal","dual","complementarity","objective"]


def main():
    source = iter(sys.stdin)
    meta = json.loads(next(source))
    print(json.dumps(meta),file=sys.stderr)
    writer = csv.writer(sys.stdout,lineterminator="\n")
    writer.writerow(FIELDS+GATES)
    pairs = defaultdict(dict)
    for line in source:
        row = json.loads(line)
        fields = [row[k] for k in FIELDS] + row["worst"]
        writer.writerow([format(x,".6g") if isinstance(x,float) else x for x in fields])
        key = (row["phase"], row["case"], row["n"], row["seed"])
        if row["solver"] in pairs[key]:
            raise ValueError(f"duplicate key {key}")
        pairs[key][row["solver"]] = row
    for phase in ("cold","warm"):
        for solver in ("osqp","piqp","piqp_dense"):
            ratios = []
            groups = 0
            for key,items in pairs.items():
                if key[0] != phase or solver not in items:
                    continue
                groups += 1
                x,ref = items["xqp"],items[solver]
                if x["passed"] == x["total"] == ref["passed"] == ref["total"]:
                    ratios.append(ref["native_us"]/x["native_us"])
            if ratios:
                print(phase,solver,"eligible",len(ratios),"/",groups,
                      "faster",sum(v>1 for v in ratios),
                      "median",round(median(ratios),3),
                      "range",round(min(ratios),3),round(max(ratios),3),file=sys.stderr)


if __name__ == "__main__":
    main()
