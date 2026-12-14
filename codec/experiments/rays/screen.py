"""Read-only GAL14 meter plus actual external and original decodes."""
from pathlib import Path
from tempfile import TemporaryDirectory
from concurrent.futures import ThreadPoolExecutor
import json
import sys

from audit import ROOT,NAMES,LADDERS,check,amounts,review
sys.path.insert(0,str(ROOT/"codec/experiments/splice"))
from run import case,get,rd,run,save,walk,SIZE,N,W,H


def stock(src,q,tools,d):
    base=d/"11"
    refined=d/"12"
    packet=d/"14"
    output=d/"decoded"
    stock=tools/"stock"
    run(stock,"encode-super",src,base,W,H,N,q)
    run(stock,"refine",base,refined,src)
    run(stock,"repack",refined,packet)
    run(stock,"unpack",packet,d/"unpack")
    check(refined.read_bytes()==(d/"unpack").read_bytes())
    run(stock,"decode",packet,output)
    check(output.stat().st_size==SIZE*N)
    metered=run(tools/"meter","meter",packet,d/"native",src)
    portable=run(tools/"portable","meter",packet,d/"portable",src)
    check(metered==portable and output.read_bytes()==(d/"native").read_bytes()==(d/"portable").read_bytes())
    stats=[]
    for row in metered.splitlines():
        v=row.split()
        check(len(v)==11)
        stats.append(list(map(int,v[:8]))+list(map(float,v[8:])))
    return dict(codec="gal14",q=q,bytes=packet.stat().st_size,stream=rd.sha(packet),
                decoded=rd.sha(output),meter=rd.sha(d/"native"),portable=rd.sha(d/"portable"),
                parts=walk(packet,"gal14",q),stats=stats)


def test(info,k,q,work,tools):
    src=work/(info["name"]+".yuv")
    check(rd.sha(src)==info["sha256"] and src.stat().st_size==N*SIZE)
    if k!="gal14":
        return case(info,k,q,work,tools)[0]
    with TemporaryDirectory(dir=work) as output:
        d=Path(output)
        r=stock(src,q,tools,d)
        metrics=rd.quality(info,src,d/"decoded",None,"",single_thread=True)
        r.update(psnr=metrics["psnr"],ssim=metrics["ssim"])
        amounts(r)
        print(info["name"],k,q,"verified",flush=True)
        return r


def main(action,tools,work):
    if action=="smoke":
        with TemporaryDirectory(dir=work) as tmp:
            d=Path(tmp)
            src=d/"fixture"
            # Oblique boundaries and local texture. This exercises the
            # stock spatial-child replay, not a scored input.
            data=bytearray()
            for t in range(N):
                for p in range(3):
                    for y in range(H>>int(bool(p))):
                        for x in range(W>>int(bool(p))):
                            if p:
                                data.append(128)
                            else:
                                edge=((7*x+3*y+4*t)%137<62)
                                data.append(37+142*edge+((x//8)^(y//8))%35)
            src.write_bytes(data)
            a=amounts(stock(src,24,tools,d))
            check(a["eligible"]>0)
            print(a)
        return
    if action=="acquire":
        work.mkdir()
        save(work/"sources.json",[get(name,work) for name in NAMES])
        return
    check(action=="measure")
    sources=json.loads((work/"sources.json").read_text())
    check([s["name"] for s in sources]==list(NAMES))
    tasks=[(s,k,q) for s in sources for k,qs in LADDERS.items() for q in qs]
    with ThreadPoolExecutor(max_workers=2) as pool:
        rows=list(pool.map(lambda a:test(*a,work,tools),tasks))
    doc=dict(ffmpeg=rd.run(["ffmpeg","-version"]).splitlines()[0],
             clips=[dict(source=s,rows=[r for r,t in zip(rows,tasks) if t[0]==s]) for s in sources])
    report=review(doc)
    save(work/"evidence.json",doc)
    print("advance",report["advance"])


if __name__=="__main__":
    main(sys.argv[1],Path(sys.argv[2]).resolve(),Path(sys.argv[3]).resolve())
