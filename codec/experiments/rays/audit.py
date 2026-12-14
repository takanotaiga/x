"""Screen only, not a measurement of a replacement bitstream."""
import json
import math
from pathlib import Path
import sys

ROOT=Path(__file__).resolve().parents[3]
sys.path.insert(0,str(ROOT/"codec/experiments/wedge"))
from study import pareto,rate

NAMES=("husky","mother_daughter","students")
LADDERS={"gal14":(14,24,42,72),"av1":(20,32,46,60),"hevc":(16,26,36,46)}


def check(ok):
    if not ok:
        raise ValueError("Rays evidence check failed")


def amounts(r):
    check(r["meter"]==r["portable"]==r["decoded"] and len(r["stats"])==18)
    check(r["parts"]["header"]==16 and sum(r["parts"].values())==r["bytes"])
    check(min(r["parts"].values())>0)
    totals=[0]*11
    for z in r["stats"]:
        n,used,top,left,blend,hybrid,old,new,direction,residual,gross=z
        check(0<=used<=n<=36*44 and min(top,left,blend,hybrid)>=0)
        check(top+left+blend+hybrid==used and 0<=new<=old<=n*64*255**2)
        check(0<=direction and 0<=2*used<=gross+1e-5 and gross<=residual+1e-5)
        totals=[x+y for x,y in zip(totals,z)]
    n,used,top,left,blend,hybrid,old,new,direction,residual,gross=totals
    total=r["bytes"]*8
    tax=n+2*used+16*8+9*(13*8+7)
    check(0<=direction+residual<total)
    return dict(eligible=n,used=used,top=top,left=left,blend=blend,hybrid=hybrid,
                old_error=old,new_error=new,direction=direction,residual=residual,
                gross=gross,tax=tax,free=(total-direction-residual)/8,
                charged=(total-gross+tax)/8)


def evaluate(rows,m):
    curves={k:pareto((r[m],r["bytes"]) for r in rows if r["codec"]==k) for k in LADDERS}
    for k in ("free","charged"):
        curves[k]=pareto((r[m],amounts(r)[k]) for r in rows if r["codec"]=="gal14")
    lo=max(line[0][0] for line in curves.values())
    hi=min(line[-1][0] for line in curves.values())
    result=dict(interval=[lo,hi],knots={k:len(v) for k,v in curves.items()},eligible=False,advance=False)
    if min(map(len,curves.values()))<3 or hi-lo<(2 if m=="psnr" else .02):
        return result
    knots=sorted({lo,hi,*(q for line in curves.values() for q,b in line if lo<q<hi)})
    def mean(line):
        return sum((b-a)*(rate(line,a)+rate(line,b)) for a,b in zip(knots,knots[1:]))/(2*(hi-lo))
    values={k:mean(v) for k,v in curves.items()}
    ratios={k:math.exp(z-values["gal14"]) for k,z in values.items() if k!="gal14"}
    result.update(eligible=True,over_gal14=ratios,advance=ratios["free"]<=.88 and ratios["charged"]<=.92)
    return result


def review(doc):
    check([c["source"]["name"] for c in doc["clips"]]==list(NAMES))
    result={}
    for c in doc["clips"]:
        s=c["source"]
        check((s["width"],s["height"],s["frames"])==(352,288,9))
        rows=c["rows"]
        check([(r["codec"],r["q"]) for r in rows]==[(k,q) for k,qs in LADDERS.items() for q in qs])
        check(all(len(r["stream"])==len(r["decoded"])==64 and r["bytes"]>0 for r in rows))
        result[s["name"]]=dict(totals=[amounts(r) for r in rows if r["codec"]=="gal14"],
                               metrics={m:evaluate(rows,m) for m in ("psnr","ssim")})
    return dict(clips=result,advance=all(m["advance"] for c in result.values() for m in c["metrics"].values()))


if __name__=="__main__":
    path=Path(sys.argv[1]) if len(sys.argv)>1 else Path(__file__).with_name("evidence.json")
    print(json.dumps(review(json.loads(path.read_text())),indent=2,allow_nan=False))
