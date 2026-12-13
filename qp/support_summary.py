"""Frozen feasibility cutoff. Never interpret a privileged trial as a deployed speed."""
import csv
from collections import defaultdict
from statistics import median
import sys
from support_cases import TASKS


def main():
    groups=defaultdict(lambda:defaultdict(list))
    with open(sys.argv[1],newline="") as f:
        for row in csv.DictReader(f):
            groups[(row["family"],int(row["n"]))][row["solver"]].append(row)
    assert sorted(groups)==sorted(TASKS)
    result=csv.writer(sys.stdout,lineterminator="\n")
    result.writerow(("family n fastest_control control_us oracle_tag oracle_us privileged_fraction "
                     "oracle_cutoff causal_verified causal_us causal_fraction v16_verified v16_us "
                     "causal_signed_hits target_signed causal_nnz").split())
    failed=defaultdict(int)
    valid=0
    def num(x):
        return format(x,".9g") if x is not None else ""
    for family,n in TASKS:
        data=groups[(family,n)]
        def ok(rows):
            return len(rows)==3 and all(row["certified"]=="1" for row in rows)
        def wall(k):
            rows=data[k]
            return median(float(r["wall_us"]) for r in rows) if len(rows)==3 else None
        def best(which):
            return min(((wall(k),k) for k,v in data.items() if which(k) and ok(v)),default=(None,""))
        ext,ref=best(lambda k:k.startswith(("osqp","piqp","proxqp")))
        privileged,name=best(lambda k:k.startswith("oracle"))
        cut=ext is not None and privileged is not None and 3*privileged<=2*ext
        key="dense" if family in ("dense25","dense75") else "links" if family.startswith("links") else "other"
        failed[key]+=int(not cut)
        c,v=wall("causal2"),wall("v16")
        causal=ok(data["causal2"])
        valid+=int(causal)
        first=data["causal2"][0]
        result.writerow([family,n,ref,num(ext),name,num(privileged),
                         num(privileged/ext) if privileged and ext else "",int(cut),
                         int(causal),num(c),num(c/ext) if causal and ext else "",
                         int(ok(data["v16"])),num(v),first["correct_signed"],first["target_nnz"],first["nnz"]])
    verdict="STOP" if failed["dense"]>=2 or failed["links"]>=2 else "REVIEW_ONLY"
    print(verdict,"misses (4,4,6):",dict(failed),"causal certified",valid,"of",len(TASKS),file=sys.stderr)


if __name__=="__main__":
    main()
