"""Splice complete-file measurements. All media stays in the supplied scratch directory."""
from pathlib import Path
from urllib.request import Request,urlopen
from tempfile import TemporaryDirectory
from concurrent.futures import ThreadPoolExecutor
import sys
import subprocess
import json
from review import NAMES,LADDERS,require,review
import zlib

ROOT=Path(__file__).resolve().parents[3]
sys.path.insert(0,str(ROOT/"benchmarks/codec"))
import rd

W,H,N=352,288,9
SIZE=W*H*3//2


def get(name,work):
    path=work/(name+".yuv")
    link=f"https://media.xiph.org/video/derf/y4m/{name}_cif.y4m"
    req=Request(link,headers={"Accept-Encoding":"identity","Range":f"bytes=0-{SIZE*N+8191}"})
    with urlopen(req,timeout=45) as r,path.open("xb") as out:
        require(r.status==200 or (r.status==206 and r.headers["Content-Range"].startswith("bytes 0-")))
        header=r.readline(2048)
        require(header.startswith(b"YUV4MPEG2 ") and header.endswith(b"\n"))
        fields={s[0]:s[1:] for s in header.decode("ascii").split()[1:]}
        require((int(fields["W"]),int(fields["H"]))==(W,H))
        require(fields.get("C","420jpeg") in ("420","420jpeg","420mpeg2","420paldv"))
        a,b=map(int,fields["F"].split(":"))
        require(a>0 and b>0)
        for _ in range(N):
            require(r.readline(1024)==b"FRAME\n")
            block=r.read(SIZE)
            require(len(block)==SIZE)
            out.write(block)
    return dict(name=name,url=link,sha256=rd.sha(path),width=W,height=H,frames=N,fps=f"{a}/{b}")


def run(*args):
    p=subprocess.run(list(map(str,args)),capture_output=True,text=True,timeout=180)
    if p.returncode or p.stderr:
        raise RuntimeError((args[:2],p.stderr[:200]))
    return p.stdout


def walk(packet,k,q):
    # Reader-independent packet order, including postfilter delay.
    data=packet.read_bytes()
    tag=k[:3].upper().encode()
    version=int(k[-2:])
    require(data[:12]==tag+bytes([version])+W.to_bytes(2,"little")+H.to_bytes(2,"little")+
            N.to_bytes(3,"little")+bytes([q]))
    require(zlib.crc32(data[:12])==int.from_bytes(data[12:16],"little"))
    parts=dict(header=16,intra=0,forward=0,b=0,display=0)
    cursor=16
    def take(role):
        nonlocal cursor
        n=int.from_bytes(data[cursor:cursor+4],"little")
        crc=int.from_bytes(data[cursor+4:cursor+8],"little")
        buf=data[cursor+8:cursor+8+n]
        require(n>=5 and len(buf)==n and buf[0]==0 and zlib.crc32(buf)==crc)
        parts[role]+=n+8
        cursor+=n+8
    def show(t):
        if version in (12,14) and t>=2:
            take("display")
    def between(a,b):
        if b<=a+1:
            return
        c=(a+b)//2
        take("b")
        between(a,c)
        show(c)
        between(c,b)
    take("intra")
    show(0)
    for a in range(0,N-1,8):
        b=min(a+8,N-1)
        take("forward")
        between(a,b)
        show(b)
    if version in (12,14):
        for _ in range(min(2,N)):
            take("display")
    require(cursor==sum(parts.values())==len(data))
    return parts


def case(info,k,q,work,tools):
    src=work/(info["name"]+".yuv")
    require(rd.sha(src)==info["sha256"] and src.stat().st_size==N*SIZE)
    rows=[]
    def score(tag,packet,output,**extra):
        require(output.stat().st_size==SIZE*N)
        metrics=rd.quality(info,src,output,None,"",single_thread=True)
        rows.append(dict(codec=tag,q=q,bytes=packet.stat().st_size,stream=rd.sha(packet),
                         decoded=rd.sha(output),psnr=metrics["psnr"],ssim=metrics["ssim"],**extra))
    with TemporaryDirectory(dir=work) as tmp:
        d=Path(tmp)
        output=d/"decoded"
        if k in ("gal","spl"):
            exe=tools/("splice" if k=="spl" else "stock")
            run(exe,"encode-super",src,d/"11",W,H,N,q)
            run(exe,"refine",d/"11",d/"12",src)
            for version in range(11,15):
                packet=d/str(version)
                tag=k+str(version)
                extra={}
                if version>=13:
                    parent=d/str(version-2)
                    run(exe,"repack",parent,packet)
                    run(exe,"unpack",packet,d/"unpack")
                    require(parent.read_bytes()==(d/"unpack").read_bytes())
                    extra["unpack"]=rd.sha(d/"unpack")
                metered=run(exe,"decode",packet,output)
                if version>=13:
                    require(rd.sha(output)==rows[version-13]["decoded"])
                if tag=="spl14":
                    twin=run(tools/"portable","decode",packet,d/"portable")
                    require(twin==metered)
                    extra["choices"]=[[int(n),int(lift),float(bits)] for n,lift,bits in
                                      (line.split() for line in metered.splitlines())]
                    require(output.read_bytes()==(d/"portable").read_bytes())
                    extra["portable"]=rd.sha(d/"portable")
                score(tag,packet,output,parts=walk(packet,tag,q),**extra)
        else:
            packet=d/"packet"
            external="aom" if k=="av1" else "hevc"
            run(*rd.encode_command(external,q,info,src,packet,"slow",None,single_thread=True,aom_lag=16))
            decoder="libdav1d" if k=="av1" else "hevc"
            run(*rd.FF,"-c:v",decoder,"-f",rd.FORMATS[external],"-i",packet,*rd.MAP,
                "-fps_mode","passthrough","-noautoscale","-pix_fmt","+yuv420p",
                "-threads","1","-c:v","rawvideo","-f","rawvideo","-n",output)
            score(k,packet,output)
    print(info["name"],k,q,"verified",flush=True)
    return rows


def save(path,obj):
    with path.open("x") as f:
        json.dump(obj,f,separators=(",",":"),allow_nan=False)
        f.write("\n")


def main(action,tools,work,stage):
    if action=="acquire":
        if stage=="transfer":
            require(review(json.loads(Path(__file__).with_name("evidence.json").read_text()))["advance"])
        work.mkdir()
        save(work/"sources.json",[get(name,work) for name in NAMES[stage]])
        return
    require(action=="measure")
    sources=json.loads((work/"sources.json").read_text())
    require([s["name"] for s in sources]==list(NAMES[stage]))
    tasks=[(s,k,q) for s in sources for k in LADDERS for q in LADDERS[k]]
    with ThreadPoolExecutor(max_workers=2) as tp:
        rows=list(tp.map(lambda arg:case(*arg,work,tools),tasks))
    clips=[dict(source=s,rows=[r for batch,t in zip(rows,tasks) if t[0]==s for r in batch]) for s in sources]
    doc=dict(ffmpeg=rd.run(["ffmpeg","-version"]).splitlines()[0],stage=stage,clips=clips)
    report=review(doc)
    save(work/"evidence.json",doc)
    print("advance",report["advance"])


if __name__=="__main__":
    main(sys.argv[1],Path(sys.argv[2]).resolve(),Path(sys.argv[3]).resolve(),sys.argv[4])
