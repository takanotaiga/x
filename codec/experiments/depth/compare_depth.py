"""Independent reset ladders and finite-menu alternatives. No media required."""
from itertools import product
import math
import json
from pathlib import Path
import sys

ROOT=Path(__file__).resolve().parents[3]
sys.path.insert(0,str(ROOT/"codec/experiments/wedge"))
from study import pareto,rate

N=27
SOURCES=(("paris_cif",352,288),("carphone_qcif",176,144))
PERIODS=(1,9,27)
SETTINGS={"gale":(10,20,40,80),"av1":(16,32,46,60),"hevc":(14,24,36,46)}
ORDER=[(k,p,q) for k,qs in SETTINGS.items() for p in PERIODS for q in qs]


def check(ok):
    if not ok:
        raise ValueError("Depth consistency check failed")


def psnr(error,samples):
    return 10*math.log10(samples*255*255/error)


def score(row,m,samples):
    return psnr(row["sse"],samples) if m=="psnr" else row[m]


def hull(line):
    # Favorable convex interpolation in quality × log size.
    result=[]
    for x,b in pareto(line):
        while len(result)>1:
            left,a=result[-2]
            mid,c=result[-1]
            if math.log(c/a)*(x-mid)<math.log(b/c)*(mid-left):
                break
            result.pop()
        result.append((x,b))
    return result


def mean(line,lo,hi):
    xs=[lo]+[x for x,b in line if lo<x<hi]+[hi]
    return sum((b-a)*(rate(line,a)+rate(line,b)) for a,b in zip(xs,xs[1:]))/(2*(hi-lo))


def schedules(rows):
    gale=[r for r in rows if r["codec"]=="gale"]
    short=[r for r in gale if r["period"]!=N]
    result=[r for r in gale if r["period"]==N]
    for choice in product(short,repeat=3):
        groups=[r["groups"][i] for i,r in enumerate(choice)]
        result.append(dict(bytes=24+sum(g["elementary"]+8*g["chunks"] for g in groups),
                           sse=sum(g["sse"] for g in groups),
                           ssim=sum(g["ssim"] for g in groups)/3))
    check(len(result)==516)
    return result


def evaluate(rows,m,samples):
    def curves(charged):
        return {(k,p):pareto((score(r,m,samples),r["bytes"] if charged else sum(r["lengths"]))
                            for r in rows if r["codec"]==k and r["period"]==p)
                for k in SETTINGS for p in PERIODS}
    lines=curves(True)
    lo=max(v[0][0] for v in lines.values())
    hi=min(v[-1][0] for v in lines.values())
    result=dict(interval=[lo,hi],eligible=False,advance=False)
    if min(map(len,lines.values()))<3 or hi-lo<(2 if m=="psnr" else .02):
        return result
    def breakdown(c):
        logs={k:[mean(c[k,p],lo,hi) for p in PERIODS] for k in SETTINGS}
        output={}
        for k in ("av1","hevc"):
            d=[a-b for a,b in zip(logs["gale"],logs[k])]
            components=[d[0],d[1]-d[0],d[2]-d[1]]
            check(abs(sum(components)-d[2])<1e-10)
            output[k]=dict(gale_over_external=[math.exp(x) for x in d],log_terms=components)
        return dict(mean_log_bytes=logs,gap=output)
    main=breakdown(lines)
    raw=curves(False)
    sensitivity=None
    if all(len(v)>=3 and v[0][0]<=lo<hi<=v[-1][0] for v in raw.values()):
        sensitivity=breakdown(raw)
    fixed=[r for r in rows if r["codec"]=="gale"]
    menu=schedules(rows)
    def point(r):
        return score(r,m,samples),r["bytes"]
    a=mean(hull(map(point,menu)),lo,hi)
    b=mean(hull(map(point,fixed)),lo,hi)
    c=main["mean_log_bytes"]["gale"][2]
    # Direct matches, no interpolants. SSIM comparisons at recorded
    # precision (both the individual and combined scores are rounded).
    direct=[]
    for r in fixed:
        if r["period"]!=N:
            continue
        target,size=point(r)
        best=min(v["bytes"] for v in menu if score(v,m,samples)>=target)
        direct.append(dict(q=r["q"],target=target,stock=size,best=best))
    result.update(eligible=True,charged=main,elementary=sensitivity,
                  menu_over_fixed=math.exp(a-b),menu_over_long=math.exp(a-c),
                  direct=direct,advance=math.exp(a-b)<.9 and math.exp(a-c)<.9)
    return result


def clip(doc):
    src=doc["source"]
    rows=doc["rows"]
    check([(r["codec"],r["period"],r["q"]) for r in rows]==ORDER)
    samples=src["width"]*src["height"]*N*3//2
    check(src["frames"]==N and src["fps"]=="30000/1001")
    for r in rows:
        p=r["period"]
        check(len(r["lengths"])==N//p and min(r["lengths"])>0)
        check(r["bytes"]==24+8*(N//p)+sum(r["lengths"]))
        check(len(r["bundle"])==len(r["display"])==64)
        check(abs(r["psnr"]-psnr(r["sse"],samples))<2e-6 and 0<r["ssim"]<=1)
        if r["codec"]=="gale":
            a=r["parts"]
            check(a["header"]==16*(N//p) and min(a["i"],a["display"])>0)
            check(sum(a.values())==sum(r["lengths"]) and min(a.values())>=0)
            check((a["first_p"]>0)==(p>1) and (a["later_p"]>0)==(p==N) and (a["b"]>0)==(p>1))
            if p!=N:
                gs=r["groups"]
                check(len(gs)==3 and sum(g["sse"] for g in gs)==r["sse"])
                check(abs(sum(g["ssim"] for g in gs)/3-r["ssim"])<1.5e-6)
                step=9//p
                for i,g in enumerate(gs):
                    check(g["chunks"]==step and g["elementary"]==sum(r["lengths"][i*step:(i+1)*step]))
                    check(abs(g["psnr"]-psnr(g["sse"],samples//3))<2e-6)
            else:
                check(not r["groups"])
        else:
            check(not r["parts"] and not r["groups"])
    return {m:evaluate(rows,m,samples) for m in ("psnr","ssim")}


def report(doc):
    check([(s["source"]["name"],s["source"]["width"],s["source"]["height"])
           for s in doc["clips"]]==list(SOURCES))
    result={s["source"]["name"]:clip(s) for s in doc["clips"]}
    return dict(clips=result,advance=all(m["advance"] for z in result.values() for m in z.values()))


if __name__=="__main__":
    path=Path(sys.argv[1]) if len(sys.argv)>1 else Path(__file__).with_name("evidence.json")
    print(json.dumps(report(json.loads(path.read_text())),indent=2,allow_nan=False))
