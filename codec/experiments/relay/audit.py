"""Screen only, not a measurement of a replacement bitstream."""
import json
import math
from pathlib import Path
import sys

ROOT=Path(__file__).resolve().parents[3]
sys.path.insert(0,str(ROOT/"codec/experiments/wedge"))
from study import pareto,rate

NAMES=("bridge_far","pamphlet","sign_irene")
LADDERS={"gal14":(14,24,42,72),"av1":(20,32,46,60),"hevc":(16,26,36,46)}
ORDER=(0,8,4,2,1,3,6,5,7)


def check(ok):
    if not ok:
        raise ValueError("Relay evidence check failed")


def amounts(r):
    check(r["meter"]==r["portable"]==r["decoded"] and len(r["stats"])==18)
    check(r["parts"]["header"]==16 and sum(r["parts"].values())==r["bytes"])
    check(min(r["parts"].values())>0)
    totals=[0]*14
    for t in range(9):
        blocks=r["stats"][2*t:2*t+2]
        check(blocks[0][0]+4*blocks[1][0]==396)
        for i,z in enumerate(blocks):
            n,e,tried,pooled,strict,used,same,past,shift,charge,all_bits,payload,free,claimed=z
            check(0<=used<=strict<=pooled<=e<=n and min(same,past,shift)>=0)
            check(same+past==used and shift<=used and (t!=0 or not past))
            check(used*(16 if i else 20)<=charge<=used*(64 if i else 68))
            check(0<=claimed<=payload+1e-5 and claimed<=free+1e-5)
            check(0<=free<=all_bits+1e-5 and all_bits>=payload-1e-5 and claimed>=charge)
            scale=1 if i else 9
            start=99*ORDER.index(t)
            check(e*scale*max(1,min(start,512))<=tried<=e*scale*min(512,start+98))
            totals=[x+y for x,y in zip(totals,z)]
    n,e,tried,pooled,strict,used,same,past,shift,charge,all_bits,payload,free,claimed=totals
    total=r["bytes"]*8
    tax=e+16*8+9*(13*8+7)
    check(0<all_bits<total and claimed<=free+1e-5)
    return dict(eligible=e,tried=tried,pooled=pooled,strict=strict,used=used,same=same,
                past=past,shifted=shift,charge=charge,tax=tax,records=all_bits,payload=payload,
                free_bits=free,claimed_bits=claimed,free=(total-free)/8,
                charged=(total-claimed+charge+tax)/8)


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
