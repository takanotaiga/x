"""Independently encode, package, parse and decode complete reset ladders."""
from pathlib import Path
from tempfile import TemporaryDirectory
from concurrent.futures import ThreadPoolExecutor
from urllib.request import Request,urlopen
from hashlib import sha256
import subprocess
import json
import struct
import sys
import zlib

from compare_depth import ROOT,SOURCES,SETTINGS,PERIODS,N,check,psnr,report
sys.path.insert(0,str(ROOT/"benchmarks/codec"))
import rd

HEADER=struct.Struct("<4sBBHHHIII")
RECORD=struct.Struct("<II")
check((HEADER.size,RECORD.size)==(24,8))


def acquire(name,w,h,d):
    link=f"https://media.xiph.org/video/derf/y4m/{name}.y4m"
    size=w*h*3//2
    path=d/(name+".yuv")
    req=Request(link,headers={"Accept-Encoding":"identity","Range":f"bytes=0-{size*N+8191}"})
    with urlopen(req,timeout=90) as r,path.open("xb") as out:
        check(r.status==200 or (r.status==206 and r.headers["Content-Range"].startswith("bytes 0-")))
        header=r.readline(2048)
        check(header.startswith(b"YUV4MPEG2 ") and header.endswith(b"\n"))
        f={s[0]:s[1:] for s in header.decode("ascii").split()[1:]}
        check((int(f["W"]),int(f["H"]),f["F"],f["I"])==(w,h,"30000:1001","p"))
        check(f.get("C","420jpeg") in ("420","420jpeg","420mpeg2","420paldv"))
        for _ in range(N):
            check(r.readline(1024)==b"FRAME\n")
            frame=r.read(size)
            check(len(frame)==size)
            out.write(frame)
    return dict(name=name,width=w,height=h,frames=N,fps="30000/1001",url=link,sha256=rd.sha(path))


def invoke(*args):
    p=subprocess.run(list(map(str,args)),capture_output=True,text=True,timeout=240)
    if p.returncode or p.stderr:
        raise RuntimeError((args[:2],p.stderr[:300]))


def header(s,codec,n):
    return HEADER.pack(b"DPT1",list(SETTINGS).index(codec),0,s["width"],s["height"],N,30000,1001,n)


def walk(data,s,q,parts):
    w,h,n=s["width"],s["height"],s["frames"]
    check(data[:12]==struct.pack("<3sBHH",b"GAL",14,w,h)+n.to_bytes(3,"little")+bytes([q]))
    check(zlib.crc32(data[:12])==int.from_bytes(data[12:16],"little"))
    parts["header"]+=16
    cursor=16
    def take(k):
        nonlocal cursor
        length,crc=RECORD.unpack_from(data,cursor)
        payload=data[cursor+8:cursor+8+length]
        check(length>=5 and len(payload)==length and not payload[0] and zlib.crc32(payload)==crc)
        cursor+=length+8
        parts[k]+=length+8
    def show(t):
        if t>=2:
            take("display")
    def between(a,b):
        if b>a+1:
            m=(a+b)//2
            take("b")
            between(a,m)
            show(m)
            between(m,b)
    take("i")
    for a in range(0,n-1,8):
        b=min(a+8,n-1)
        take("first_p" if a==0 else "later_p")
        between(a,b)
        show(b)
    for _ in range(min(2,n)):
        take("display")
    check(cursor==len(data))


def encode(s,k,q,raw,d,exe):
    packet=d/"packet"
    src=d/"chunk.yuv"
    src.write_bytes(raw)
    if k=="gale":
        invoke(exe,"encode-super",src,d/"base",s["width"],s["height"],s["frames"],q)
        invoke(exe,"refine",d/"base",d/"display",src)
        invoke(exe,"repack",d/"display",packet)
        invoke(exe,"unpack",packet,d/"reverse")
        check((d/"display").read_bytes()==(d/"reverse").read_bytes())
    else:
        ext="aom" if k=="av1" else "hevc"
        invoke(*rd.encode_command(ext,q,s,src,packet,"slow",None,single_thread=True,aom_lag=16))
    return packet.read_bytes()


def decode(s,k,q,packet,d,exe,parts):
    packed=d/"parse"
    packed.write_bytes(packet)
    out=d/"out"
    if k=="gale":
        walk(packet,s,q,parts)
        invoke(exe,"decode",packed,out)
    else:
        decoder,fmt=("libdav1d","obu") if k=="av1" else ("hevc","hevc")
        invoke(*rd.FF,"-c:v",decoder,"-f",fmt,"-i",packed,*rd.MAP,
               "-fps_mode","passthrough","-noautoscale","-pix_fmt","+yuv420p",
               "-threads","1","-c:v","rawvideo","-f","rawvideo","-n",out)
    check(out.stat().st_size==s["width"]*s["height"]*s["frames"]*3//2)
    return out.read_bytes()


SQUARE=[(i if i<=255 else i-511)**2 for i in range(511)]


def score(s,ref,out,d):
    check(len(ref)==len(out)==s["width"]*s["height"]*s["frames"]*3//2)
    (d/"ref").write_bytes(ref)
    (d/"out").write_bytes(out)
    scores=rd.quality(s,d/"ref",d/"out",None,"",single_thread=True)
    sse=sum(SQUARE[x-y] for x,y in zip(ref,out))
    check(abs(psnr(sse,len(ref))-scores["psnr"])<2e-6)
    return dict(sse=sse,ssim=scores["ssim"],psnr=scores["psnr"])


def run(s,k,period,q,exe,d):
    source=d/(s["name"]+".yuv")
    check(rd.sha(source)==s["sha256"])
    raw=source.read_bytes()
    chunk={**s,"frames":period}
    count=N//period
    size=len(raw)//count
    check(size==period*s["width"]*s["height"]*3//2)
    bundle=bytearray(header(s,k,count))
    for i in range(count):
        with TemporaryDirectory(dir=d) as tmp:
            packet=encode(chunk,k,q,raw[i*size:(i+1)*size],Path(tmp),exe)
        bundle+=RECORD.pack(period,len(packet))
        bundle+=packet
    check(bundle[:24]==header(s,k,count))
    cursor=24
    parts=dict(header=0,i=0,first_p=0,later_p=0,b=0,display=0) if k=="gale" else {}
    display=bytearray()
    lengths=[]
    for _ in range(count):
        n,length=RECORD.unpack_from(bundle,cursor)
        packet=bundle[cursor+8:cursor+8+length]
        check(n==period and length>0 and len(packet)==length)
        with TemporaryDirectory(dir=d) as tmp:
            display+=decode(chunk,k,q,packet,Path(tmp),exe,parts)
        lengths.append(length)
        cursor+=8+length
    check(cursor==len(bundle) and len(display)==len(raw))
    if parts:
        check(sum(parts.values())==sum(lengths))
    with TemporaryDirectory(dir=d) as tmp:
        joined=score(s,raw,display,Path(tmp))
        groups=[]
        if k=="gale" and period!=N:
            span=len(raw)//3
            streams=9//period
            for i in range(3):
                seg=slice(i*span,(i+1)*span)
                rates=lengths[streams*i:streams*(i+1)]
                group=score({**s,"frames":9},raw[seg],display[seg],Path(tmp))
                groups.append(dict(elementary=sum(rates),chunks=streams,**group))
            check(sum(g["sse"] for g in groups)==joined["sse"])
            check(abs(sum(g["ssim"] for g in groups)/3-joined["ssim"])<1.5e-6)
    print(s["name"],k,period,q,"verified",flush=True)
    return dict(codec=k,period=period,q=q,bytes=cursor,lengths=lengths,parts=parts,groups=groups,
                bundle=sha256(bundle).hexdigest(),display=sha256(display).hexdigest(),**joined)


def save(path,doc):
    with path.open("x") as f:
        json.dump(doc,f,separators=(",",":"),allow_nan=False)
        f.write("\n")


def main(action,exe,d):
    if action=="acquire":
        d.mkdir()
        save(d/"sources.json",[acquire(name,w,h,d) for name,w,h in SOURCES])
        return
    check(action=="measure")
    sources=json.loads((d/"sources.json").read_text())
    check([(s["name"],s["width"],s["height"]) for s in sources]==list(SOURCES))
    tasks=[(s,k,p,q) for s in sources for k,qs in SETTINGS.items() for p in PERIODS for q in qs]
    def do(t):
        s,k,p,q=t
        path=d/(s["name"]+"-"+k+"-"+str(p)+"-"+str(q)+".json")
        measured=run(*t,exe,d)
        save(path,measured)
        return measured
    with ThreadPoolExecutor(max_workers=2) as pool:
        rows=list(pool.map(do,tasks))
    doc=dict(ffmpeg=rd.run(["ffmpeg","-version"]).splitlines()[0],
             clips=[dict(source=s,rows=[r for r,t in zip(rows,tasks) if t[0]==s]) for s in sources])
    result=report(doc)
    save(d/"evidence.json",doc)
    print("advance",result["advance"])


if __name__=="__main__":
    main(sys.argv[1],Path(sys.argv[2]).resolve(),Path(sys.argv[3]).resolve())
