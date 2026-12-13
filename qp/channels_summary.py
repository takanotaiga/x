"""Reduce one fixed-budget channels_bench CSV; no pooling across seeds."""
from collections import Counter,defaultdict
import csv
from statistics import median
import sys


def summarize(src):
    table=defaultdict(lambda:defaultdict(list))
    rejected=Counter()
    for r in csv.DictReader(src):
        table[(r["case"],int(r["n"]))][r["solver"]].append(r)

    def metric(rows,key,tag):
        phase=("cold" if key in ("setup","solve","cold") else
               "warm" if key in ("update","five","peak") else "both")
        if len(rows)==1:
            rejected[key,tag,rows[0]["status"]]+=1
            return None
        assert [(int(r["repeat"]),int(r["step"])) for r in rows]==[
                (repeat,step) for repeat in range(2) for step in range(6)]
        rr=[r for r in rows if phase=="both" or (r["step"]=="0")==(phase=="cold")]
        if any(r["passed"]!="1" for r in rr):
            failures={r["status"] for r in rr if r["status"]!="solved"}
            if not failures:
                failures={k for k in ("primal","dual","complementarity","relative_gap")
                          if any(float(r[k])>1e-6 for r in rr)}
            rejected[key,tag,"+".join(sorted(failures)) or "rounded"]+=1
            return None
        if key=="wall":
            return median(float(r["full_wall_us"]) for r in rr if r["full_wall_us"])
        if key in ("five","native"):
            return median(sum(float(r["native_us"]) for r in rr if int(r["repeat"])==rep)
                          for rep in (0,1))
        col={"setup":"setup_us","solve":"solve_update_us"}.get(key,"native_us")
        vals=[float(r[col]) for r in rr]
        return max(vals) if key=="peak" else median(vals)

    for key in ("setup","solve","cold","update","five","native","wall","peak"):
        ratios=defaultdict(list)
        measured=defaultdict(list)
        for (name,n),group in table.items():
            assert set(group)=={"xqp","prior","osqp_1","osqp_5","osqp_10","osqp_25","piqp","proxqp"}
            tt={t:metric(rr,key,t) for t,rr in group.items()}
            x=tt["xqp"]
            if x is None:
                print(key,name,n,"xqp_unverified")
                continue
            measured["xqp"].append(x)
            detail=[]
            for ref in ("prior","external","osqp","piqp","proxqp"):
                options=[(v,tag) for tag,v in tt.items() if v is not None and (
                         tag==ref or (ref=="external" and tag not in ("xqp","prior")) or
                         (ref=="osqp" and tag.startswith("osqp_")))]
                if not options:
                    detail.append("-")
                    continue
                value,winner=min(options)
                ratios[ref].append(value/x)
                measured[ref].append(value)
                detail.append(f"{value/x:.3f}:{winner}")
            print(key,name,n,round(x,3),*detail)
        for ref,values in ratios.items():
            print("ratios",key,ref,round(median(values),3),sum(v>1 for v in values),"/",len(values))
        print("times",key,{k:round(median(v),3) for k,v in measured.items()})
    for (key,tag,reason),count in sorted(rejected.items()):
        if key in ("cold","update"):
            print("failed",key,tag,reason,count)


if __name__=="__main__":
    summarize(sys.stdin)
