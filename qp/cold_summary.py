"""Only compare a group when all three fresh instances verify."""
import csv
from collections import Counter,defaultdict
from statistics import median
import sys


def summarize(src):
    table=defaultdict(lambda:defaultdict(list))
    failed=Counter()
    for r in csv.DictReader(src):
        table[(r["case"],int(r["n"]))][r["solver"]].append(r)
    assert len(table)==18
    for key in ("native_us","wall_us"):
        ratios=defaultdict(list)
        measured=defaultdict(list)
        by_family=defaultdict(list)
        for (name,n),group in table.items():
            assert len(group)==(10 if name.startswith("dense") else 8)
            tt={}
            for tag,rows in group.items():
                if len(rows)==1 or any(r["passed"]!="1" for r in rows):
                    status={r["status"] for r in rows if r["status"]!="solved"}
                    if not status:
                        status={k for k in ("primal","dual","complementarity","relative_gap")
                                if any(float(r[k])>1e-6 for r in rows)}
                    if key=="wall_us":
                        failed[tag,"+".join(sorted(status)) or "rounded"]+=1
                    continue
                assert [int(r["repeat"]) for r in rows]==[0,1,2]
                tt[tag]=median(float(r[key]) for r in rows)
            if "xqp" not in tt:
                print(key,name,n,"unverified")
                continue
            x=tt["xqp"]
            measured["xqp"].append(x)
            if key=="wall_us":
                for component in ("setup_us","solve_us"):
                    measured[component].append(median(float(r[component]) for r in group["xqp"]))
            detail=[]
            for ref in ("prior","external","osqp","piqp","proxqp","piqp_dense","proxqp_dense"):
                options=[(v,tag) for tag,v in tt.items() if (
                         tag==ref or (ref=="external" and tag not in ("xqp","prior")) or
                         (ref=="osqp" and tag.startswith("osqp_")))]
                if not options:
                    detail.append("-")
                    continue
                value,winner=min(options)
                ratios[ref].append(value/x)
                measured[ref].append(value)
                if ref in ("prior","external"):
                    by_family[ref,name].append(value/x)
                detail.append(f"{value/x:.3f}:{winner}")
            print(key,name,n,round(x,3),*detail)
        for ref,values in ratios.items():
            print("ratios",key,ref,round(median(values),3),sum(v>1 for v in values),"/",len(values))
        for (ref,name),values in by_family.items():
            print("family",key,ref,name,round(median(values),3))
        print("times",key,{k:round(median(v),3) for k,v in measured.items()})
    for (tag,reason),count in sorted(failed.items()):
        print("failed",tag,reason,count)


if __name__=="__main__":
    summarize(sys.stdin)
