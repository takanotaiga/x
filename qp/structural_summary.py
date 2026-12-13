"""Paired native speedups with strict group eligibility."""
import csv
import sys
from collections import defaultdict
from statistics import median

def summarize(src):
    by_case = defaultdict(dict)
    for row in csv.DictReader(src):
        by_case[row["case"],int(row["n"]),row["phase"]][row["solver"]] = row
    def valid(x):
        return x["status"]=="solved" and x["passed"]==x["total"] and int(x["total"])>0
    def native(x):
        return float(x["native_us"])
    for phase in ("cold","warm"):
        for solver in ("osqp_best","piqp","proxqp","piqp_dense","proxqp_dense","best_control","prior"):
            total = 0
            eligible = []
            for key,rows in by_case.items():
                if key[-1] != phase:
                    continue
                refs = [v for k,v in rows.items() if k == solver or
                        (solver=="osqp_best" and k.startswith("osqp_")) or
                        (solver=="best_control" and (k.startswith("osqp_") or k in ("piqp","proxqp","piqp_dense","proxqp_dense")))]
                if not refs:
                    continue
                total += 1
                times = [native(ref) for ref in refs if valid(ref)]
                tested = rows["xqp"]
                if valid(tested) and times:
                    eligible.append((min(times)/native(tested),key[0],key[1]))
            if eligible:
                families = defaultdict(list)
                for ratio,case,n in eligible:
                    families[case].append(ratio)
                print(phase,solver,"eligible",len(eligible),"/",total,
                      "faster",sum(r[0]>1 for r in eligible),
                      "median",round(median(r[0] for r in eligible),3),
                      "family_median",round(median(median(r) for r in families.values()),3),
                      "worst",min(eligible),"best",max(eligible))
                if solver == "best_control":
                    print("grouped:",{k:round(median(v),3) for k,v in families.items()})
    for key,rows in by_case.items():
        for tag,row in rows.items():
            if not valid(row):
                print("not eligible",key,tag,row["status"],row["passed"],"/",row["total"])

if __name__ == "__main__":
    summarize(sys.stdin)
