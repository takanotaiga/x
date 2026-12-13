"""Replay the frozen stop rule from complete packet records only."""
import argparse
import csv
from collections import defaultdict
from fractions import Fraction as F
from pathlib import Path
from statistics import median
import sys
from affine_gate import NATIVE,methods
from affine_cases import TASKS


def fmt(v):
    return format(float(v),".8g") if v is not None else ""


def main():
    ap=argparse.ArgumentParser()
    ap.add_argument("csv")
    ap.add_argument("log")
    args=ap.parse_args()
    demand={(i,k) for i,(family,n,mode) in enumerate(TASKS) for k in methods(family,i)}
    last=Path(args.log).read_text().splitlines()[-1].split()
    if last[:4]!=["COMPLETE","packets",str(len(demand)),"seconds"] or float(last[4])>180:
        raise SystemExit("INCOMPLETE: preserve without scoring")
    records=defaultdict(list)
    with open(args.csv,newline="") as f:
        for row in csv.DictReader(f):
            idx=int(row["id"])
            assert (row["family"],int(row["n"]),row["equalities"])==TASKS[idx]
            records[idx,row["method"]].append(row)
    if set(records)!=demand:
        raise SystemExit("INCOMPLETE: missing packet; preserve without scoring")
    for rows in records.values():
        if [r["repeat"] for r in rows] not in (["0","1","2"],[""]):
            raise SystemExit("INCOMPLETE: short packet; preserve without scoring")
    def valid(rows):
        return len(rows)==3 and all(r["certified"]=="1" for r in rows)
    def wall(rows):
        return median(int(r["wall_ns"]) for r in rows) if len(rows)==3 else None
    out=csv.writer(sys.stdout,lineterminator="\n")
    out.writerow(("id family n route removed retained_rows affine_valid affine_us v16_valid v16_us "
                  "v16_cold_valid v16_cold_us fastest_v16 fastest_external external_us "
                  "external_over_affine v16_over_affine affine_over_default misses").split())
    speed,old,overhead=[],[],[]
    missing=[]
    passed=coverage=bad_status=0
    for i,(family,n,kind) in enumerate(TASKS):
        data={tag:records[i,tag] for tag in methods(family,i)}
        assert len({r["model_sha256"] for rows in data.values() for r in rows})==1
        def best(keys):
            return min(((wall(data[k]),k) for k in keys if valid(data[k])),default=(None,""))
        base,base_method=best(NATIVE[:2])
        external,control=best([k for k in data if k not in NATIVE])
        ours=data["affine"]
        eligible=valid(ours)
        t=wall(ours)
        rel_ext=F(external,t) if eligible and external else None
        rel_base=F(base,t) if eligible and base else None
        rel_default=F(t,wall(data["v16"])) if eligible and valid(data["v16"]) else None
        rejects=[]
        for k,rows in data.items():
            if not valid(rows):
                rejects.append(k+":"+("_".join(sorted(set(r["status"] for r in rows)))))
        if not external:
            missing.append((i,"external"))
        if base and not eligible:
            coverage+=1
        if any(r["status"] in ("primal_infeasible","dual_infeasible") or
               (r["status"]=="solved" and r["certified"]!="1") for r in ours):
            bad_status+=1
        if i<4:
            if not base:
                missing.append((i,"v16"))
            passed+=int(eligible)
            if rel_ext is not None:
                speed.append(rel_ext)
            if rel_base is not None:
                old.append(rel_base)
        elif i<7:
            if not valid(data["v16"]):
                missing.append((i,"default"))
            if rel_default is not None:
                overhead.append(rel_default)
        native=[]
        for name in ("affine","v16","v16_cold"):
            w=wall(data[name])
            native.extend([int(valid(data[name])),fmt(F(w,1000)) if w else ""])
        out.writerow([i,family,n,ours[0]["route"],ours[0]["removed"],ours[0]["retained_rows"],
                      *native,base_method,control,fmt(F(external,1000)) if external else "",
                      fmt(rel_ext),fmt(rel_base),fmt(rel_default),"|".join(rejects)])
    wins=sum(t>1 for t in speed)
    qualifies=(passed==4 and wins>=3 and len(speed)==4 and median(speed)>=F(3,2)
               and len(old)==4 and median(old)>=2 and coverage==bad_status==0
               and len(overhead)==3 and median(overhead)<=F(11,10))
    verdict="INCONCLUSIVE" if missing else "REVIEW_ONLY" if qualifies else "STOP"
    print(verdict,"missing",missing,"targets_verified",passed,"target_external_wins",wins,
          "coverage_losses",coverage,"wrong_or_uncertified_solved",bad_status,file=sys.stderr)
    for name,r,size in (("external/affine",speed,4),("best_v16/affine",old,4),
                        ("affine/default_no_reduction",overhead,3)):
        print(name,len(r),"/",size,fmt(median(r)) if len(r)==size else "undefined",file=sys.stderr)


if __name__=="__main__":
    main()
