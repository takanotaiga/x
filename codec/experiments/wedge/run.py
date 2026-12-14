"""Only original GAL14 / AV1 / HEVC streams are measured and decoded."""
from pathlib import Path
from urllib.request import Request,urlopen
from tempfile import TemporaryDirectory
from concurrent.futures import ThreadPoolExecutor
import sys
import subprocess
import json
from study import NAMES,LADDERS,require,review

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


def case(info,k,q,work,tools):
    src=work/(info["name"]+".yuv")
    require(rd.sha(src)==info["sha256"] and src.stat().st_size==N*SIZE)
    with TemporaryDirectory() as tmp:
        d=Path(tmp)
        packet=d/"packet"
        output=d/"decoded"
        extra={}
        if k=="gal14":
            exe=tools/"stock"
            run(exe,"encode-super",src,d/"base",W,H,N,q)
            run(exe,"refine",d/"base",d/"refined",src)
            run(exe,"repack",d/"refined",packet)
            run(exe,"decode",packet,output)
            run(exe,"unpack",packet,d/"unpacked")
            require((d/"unpacked").read_bytes()==(d/"refined").read_bytes())
            lines=run(tools/"meter","meter",packet,d/"observed",src).splitlines()
            require((d/"observed").read_bytes()==output.read_bytes())
            def parse(line):
                v=line.split()
                require(len(v)==14)
                return list(map(int,v[:10]))+list(map(float,v[10:]))
            extra=dict(meter=rd.sha(d/"observed"),pictures=list(map(parse,lines)))
        else:
            external="aom" if k=="av1" else "hevc"
            run(*rd.encode_command(external,q,info,src,packet,"slow",None,single_thread=True,aom_lag=16))
            decoder="libdav1d" if k=="av1" else "hevc"
            run(*rd.FF,"-c:v",decoder,"-f",rd.FORMATS[external],"-i",packet,*rd.MAP,
                "-fps_mode","passthrough","-noautoscale","-pix_fmt","+yuv420p",
                "-threads","1","-c:v","rawvideo","-f","rawvideo","-n",output)
        require(output.stat().st_size==SIZE*N)
        metrics=rd.quality(info,src,output,None,"",single_thread=True)
        print(info["name"],k,q,"verified",flush=True)
        return dict(codec=k,q=q,bytes=packet.stat().st_size,stream=rd.sha(packet),decoded=rd.sha(output),
                    psnr=metrics["psnr"],ssim=metrics["ssim"],**extra)


def save(path,obj):
    with path.open("x") as f:
        json.dump(obj,f,separators=(",",":"),allow_nan=False)
        f.write("\n")


def main(action,tools,work):
    if action=="acquire":
        work.mkdir()
        save(work/"sources.json",[get(name,work) for name in NAMES])
        return
    require(action=="measure")
    sources=json.loads((work/"sources.json").read_text())
    require([s["name"] for s in sources]==list(NAMES))
    tasks=[(s,k,q) for s in sources for k in LADDERS for q in LADDERS[k]]
    with ThreadPoolExecutor(max_workers=2) as tp:
        rows=list(tp.map(lambda arg:case(*arg,work,tools),tasks))
    clips=[dict(source=s,rows=[r for r,t in zip(rows,tasks) if t[0]==s]) for s in sources]
    report=review(clips)
    save(work/"evidence.json",dict(ffmpeg=rd.run(["ffmpeg","-version"]).splitlines()[0],clips=clips))
    print("advance",report["advance"])


if __name__=="__main__":
    main(sys.argv[1],Path(sys.argv[2]).resolve(),Path(sys.argv[3]).resolve())
