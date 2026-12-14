"""Replay the preregistered finite-interval comparison from aggregates."""
from pathlib import Path
import json
import math
import sys

ROOT=Path(__file__).resolve().parents[3]
sys.path.insert(0,str(ROOT/"codec/experiments/wedge"))
from study import pareto,rate

NAMES={"development":("flower","highway","silent"),"transfer":("husky","bridge_close","paris")}
Q=(14,22,34,50)
LADDERS={"gal":Q,"shf":Q,"av1":(20,32,44,56),"hevc":(16,24,32,40)}
ORDER=[(k+str(v),q) for k,qs in LADDERS.items() for q in qs
       for v in ((11,12,13,14) if k in ("gal","shf") else ("",))]


def require(ok):
    if not ok:
        raise ValueError("Shelf evidence mismatch")


def ledger():
    base=ROOT/"codec/experiments/support-map"
    tier=(base/"stats.txt").read_text().splitlines()[0].split()
    require(tier[:2]==["layer","0"])
    bits=list(map(float,tier[7::2]))
    n=json.loads((base/"protocol.json").read_text())["bytes"]
    require(n==311810 and len(bits)==6 and sum(bits[2:])>8*n*.35)
    return dict(bytes=n,anchor_fraction=sum(bits)/(8*n),spectral_fraction=sum(bits[2:])/(8*n))


def evaluate(rows,metric,stage):
    groups={k:[r for r in rows if r["codec"]==k] for k in ("shf14","gal14","av1","hevc")}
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
    ratios={k:math.exp(cost["shf14"]-v) for k,v in cost.items() if k!="shf14"}
    def ceiling(k):
        if stage=="transfer":
            return .90
        return .92 if k in ("gal14","gale") else 1.
    res.update(eligible=True,shelf_over=ratios,advance=all(v<=ceiling(k) for k,v in ratios.items()))
    return res


def process(clip,stage):
    rows=clip["rows"]
    src=clip["source"]
    require((src["width"],src["height"],src["frames"])==(352,288,17))
    require([(r["codec"],r["q"]) for r in rows]==ORDER)
    index={(r["codec"],r["q"]):r for r in rows}
    for r in rows:
        k,q=r["codec"],r["q"]
        require(min(r["bytes"],r["psnr"],r["ssim"])>0 and r["ssim"]<=1)
        require(len(r["stream"])==len(r["decoded"])==64)
        if k[:3] not in ("gal","shf"):
            continue
        parts=r["parts"]
        require(sum(parts.values())==r["bytes"] and parts["header"]==16)
        require(min(parts.values())>=0 and min(parts["intra"],parts["forward"],parts["b"])>0)
        require((parts["canvas_i"]>0 and parts["canvas_p"]>0)==k.startswith("shf"))
        require((parts["display"]>0)==(int(k[-2:])%2==0))
        if k.endswith(("13","14")):
            base=index[k[:3]+str(int(k[-2:])-2),q]
            require(base["stream"]==r["unpack"] and base["decoded"]==r["decoded"])
            require(all(base[m]==r[m] for m in ("psnr","ssim")))
        if k=="shf14":
            require(r["portable"]==r["decoded"])
    return {m:evaluate(rows,m,stage) for m in ("psnr","ssim")}


def review(doc):
    stage=doc["stage"]
    require([clip["source"]["name"] for clip in doc["clips"]]==list(NAMES[stage]))
    results={clip["source"]["name"]:process(clip,stage) for clip in doc["clips"]}
    return dict(prior=ledger(),stage=stage,clips=results,
                advance=all(m["advance"] for clip in results.values() for m in clip.values()))


if __name__=="__main__":
    path=Path(sys.argv[1]) if len(sys.argv)>1 else Path(__file__).with_name("evidence.json")
    print(json.dumps(review(json.loads(path.read_text())),indent=2,allow_nan=False))
