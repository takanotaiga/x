"""Reprice the observed spans, not an alternative decoded video."""
import json
import math
from pathlib import Path
import sys

NAMES=("news","soccer","tempete")
LADDERS={"gal14":(18,26,38),"av1":(20,32,44,56),"hevc":(16,24,32,40)}


def require(flag):
    if not flag:
        raise ValueError("wedge experiment check failed")


def counts(row):
    seen=0
    sums=[0]*14
    require(len(row["pictures"])==7 and row["meter"]==row["decoded"])
    for p in row["pictures"]:
        tiles,mixed,chosen,wedge,pixels,sse,best,rec,bins,advance,part,bits,gain,ideal=p
        require(0<=wedge<=chosen<=tiles and 0<=mixed<=tiles)
        require(256*tiles<=pixels<=1024*tiles and pixels<=352*288)
        require(0<=best<=sse and rec>=0 and bins>=tiles and advance>=0)
        require(abs(advance*8+part-bits)<1e-5 and 0<=gain<=ideal+1e-6 and ideal<=bits+1e-6)
        require(gain+5*chosen<=bits+1e-6)
        seen+=pixels
        sums=[x+y for x,y in zip(sums,p)]
    require(0<seen<=7*352*288 and sums[5]>0)
    total=row["bytes"]*8
    tax=sums[0]+128+7*(13*8+7)
    require(0<sums[11]<total)
    return dict(tiles=sums[0],mixed=sums[1],chosen=sums[2],soft=sums[3],pixels=seen,
                sse=sums[5],alternate=sums[6],rec=sums[7],bits=sums[11],tax=tax,
                free=(total-sums[11])/8,ideal=(total-sums[13]+tax)/8,
                proxy=(total-sums[12]+tax)/8)


def pareto(points):
    out=[]
    for q,b in sorted(points,key=lambda z:(-z[0],z[1])):
        require(math.isfinite(q) and math.isfinite(b) and b>0)
        if not out or b<out[-1][1]:
            out.append((q,b))
    return out[::-1]


def rate(line,x):
    for (a,p),(b,q) in zip(line,line[1:]):
        if a<=x<=b:
            return math.log(p)+(x-a)/(b-a)*math.log(q/p)
    raise ValueError("no extrapolation")


def evaluate(rows,metric):
    lines={k:pareto((r[metric],r["bytes"]) for r in rows if r["codec"]==k) for k in LADDERS}
    for k in ("free","ideal","proxy"):
        lines[k]=pareto((r[metric],counts(r)[k]) for r in rows if r["codec"]=="gal14")
    lo=max(y[0][0] for y in lines.values())
    hi=min(y[-1][0] for y in lines.values())
    result=dict(interval=[lo,hi],eligible=False,advance=False)
    if min(map(len,lines.values()))<3 or hi-lo<(2 if metric=="psnr" else .02):
        return result
    x=sorted({lo,hi,*(q for line in lines.values() for q,b in line if lo<q<hi)})
    def mean(line):
        return sum((b-a)*(rate(line,a)+rate(line,b)) for a,b in zip(x,x[1:]))/(2*(hi-lo))
    refs={k:mean(y) for k,y in lines.items()}
    rel={k:math.exp(refs[k]-refs["gal14"]) for k in ("free","ideal","proxy","av1","hevc")}
    result.update(eligible=True,over_gal14=rel,advance=rel["ideal"]<=.88 and rel["proxy"]<=.92)
    return result


def review(records):
    require([r["source"]["name"] for r in records]==list(NAMES))
    measures={}
    for clip in records:
        rows=clip["rows"]
        require([(r["codec"],r["q"]) for r in rows]==[(k,q) for k in LADDERS for q in LADDERS[k]])
        require(all(len(r["decoded"])==64 and len(r["stream"])==64 and r["bytes"]>0 for r in rows))
        stats=[counts(r) for r in rows if r["codec"]=="gal14"]
        sse=1-sum(r["alternate"] for r in stats)/sum(r["sse"] for r in stats)
        outcome={m:evaluate(rows,m) for m in ("psnr","ssim")}
        measures[clip["source"]["name"]]=dict(eligible_predictor_sse_reduction=sse,
                                               totals=stats,metrics=outcome)
    return dict(advance=all(m["advance"] for c in measures.values() for m in c["metrics"].values()),
                clips=measures)


if __name__=="__main__":
    path=Path(sys.argv[1]) if len(sys.argv)>1 else Path(__file__).with_name("evidence.json")
    print(json.dumps(review(json.loads(path.read_text())["clips"]),indent=2,allow_nan=False))
