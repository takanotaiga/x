"""Replay the preregistered finite-interval comparison from aggregates."""
from pathlib import Path
import json
import math
import sys

ROOT=Path(__file__).resolve().parents[3]
sys.path.insert(0,str(ROOT/"codec/experiments/wedge"))
from study import pareto,rate

NAMES={"development":("bowing","hall_monitor","mad900"),"transfer":("mother_daughter","students","bridge_far")}
Q=(14,22,34,50)
LADDERS={"gal":Q,"spl":Q,"av1":(20,32,44,56),"hevc":(16,24,32,40)}
ORDER=[(k+str(v),q) for k,qs in LADDERS.items() for q in qs
       for v in ((11,12,13,14) if k in ("gal","spl") else ("",))]


def require(ok):
    if not ok:
        raise ValueError("Splice evidence mismatch")


def evaluate(rows,metric,stage):
    groups={k:[r for r in rows if r["codec"]==k] for k in ("spl14","gal14","av1","hevc")}
    groups["gale"]=[r for r in rows if r["codec"].startswith("gal")]
    curves={k:pareto((r[metric],r["bytes"]) for r in rs) for k,rs in groups.items()}
    lo=max(line[0][0] for line in curves.values())
    hi=min(line[-1][0] for line in curves.values())
    res=dict(interval=[lo,hi],knots={k:len(line) for k,line in curves.items()},
             eligible=False,advance=False)
    if min(map(len,curves.values()))<3 or hi-lo<(2 if metric=="psnr" else .02):
        return res
    grid=sorted({lo,hi,*(x for line in curves.values() for x,b in line if lo<x<hi)})
    def mean(line):
        return sum((b-a)*(rate(line,a)+rate(line,b)) for a,b in zip(grid,grid[1:]))/(2*(hi-lo))
    cost={k:mean(line) for k,line in curves.items()}
    ratios={k:math.exp(cost["spl14"]-v) for k,v in cost.items() if k!="spl14"}
    # Subtract measured selector prices, not a new encode or decoder.
    hypothetical=pareto((r[metric],r["bytes"]-sum(v[2] for v in r["choices"])/8)
                         for r in groups["spl14"])
    if len(hypothetical)==len(groups["spl14"]):
        res["no_selector_over_gal14"]=math.exp(mean(hypothetical)-cost["gal14"])
    def ceiling(k):
        if stage=="transfer":
            return .90
        return .92 if k in ("gal14","gale") else 1.
    res.update(eligible=True,splice_over=ratios,advance=all(v<=ceiling(k) for k,v in ratios.items()))
    return res


def process(clip,stage):
    rows=clip["rows"]
    src=clip["source"]
    require((src["width"],src["height"],src["frames"])==(352,288,9))
    require([(r["codec"],r["q"]) for r in rows]==ORDER)
    index={(r["codec"],r["q"]):r for r in rows}
    for r in rows:
        k,q=r["codec"],r["q"]
        require(min(r["bytes"],r["psnr"],r["ssim"])>0 and r["ssim"]<=1)
        require(len(r["stream"])==len(r["decoded"])==64)
        if k[:3] not in ("gal","spl"):
            continue
        parts=r["parts"]
        require(sum(parts.values())==r["bytes"] and parts["header"]==16)
        require(min(parts.values())>=0 and min(parts["intra"],parts["forward"],parts["b"])>0)
        require((parts["display"]>0)==(int(k[-2:])%2==0))
        if k.endswith(("13","14")):
            base=index[k[:3]+str(int(k[-2:])-2),q]
            require(base["stream"]==r["unpack"] and base["decoded"]==r["decoded"])
            require(all(base[m]==r[m] for m in ("psnr","ssim")))
        if k=="spl14":
            require(r["portable"]==r["decoded"] and len(r["choices"])==2)
            for n,lift,bits in r["choices"]:
                require(0<=lift<=n and 0<=bits<=12.1*n)
    counters=[r["choices"] for r in rows if r["codec"]=="spl14"]
    require(sum(k[0] for ls in counters for k in ls)>0)
    return {m:evaluate(rows,m,stage) for m in ("psnr","ssim")}


def review(doc):
    stage=doc["stage"]
    require([clip["source"]["name"] for clip in doc["clips"]]==list(NAMES[stage]))
    results={clip["source"]["name"]:process(clip,stage) for clip in doc["clips"]}
    return dict(stage=stage,clips=results,
                advance=all(m["advance"] for clip in results.values() for m in clip.values()))


if __name__=="__main__":
    path=Path(sys.argv[1]) if len(sys.argv)>1 else Path(__file__).with_name("evidence.json")
    print(json.dumps(review(json.loads(path.read_text())),indent=2,allow_nan=False))
