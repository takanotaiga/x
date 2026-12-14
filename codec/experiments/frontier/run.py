"""Xiph prefix acquisition and private matched-distortion sweep."""
import json
import sys
import subprocess
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from tempfile import TemporaryDirectory
from urllib.request import urlopen, Request
from curve import NAMES, XQ, SCALES, require, evaluate

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parents[2] / "benchmarks/codec"))
import rd

W,H,N = 352,288,9
SIZE = W*H*3//2
ARGS = [W,H,N]


def save(path, value):
    with path.open("x") as f:
        json.dump(value, f, allow_nan=False, separators=(",",":"))
        f.write("\n")


def acquire(name, work):
    url = f"https://media.xiph.org/video/derf/y4m/{name}_cif.y4m"
    req = Request(url, headers={"Range":f"bytes=0-{N*SIZE+8191}","Accept-Encoding":"identity"})
    path = work/(name+".yuv")
    with urlopen(req, timeout=45) as r, path.open("xb") as f:
        require(r.status == 200 or (r.status == 206 and r.headers["Content-Range"].startswith("bytes 0-")))
        head = r.readline(2048)
        require(head.startswith(b"YUV4MPEG2 ") and head.endswith(b"\n"))
        spec = {field[0]:field[1:] for field in head.decode("ascii").split()[1:]}
        require((int(spec["W"]),int(spec["H"])) == (W,H))
        require(spec.get("C","420jpeg") in ("420","420jpeg","420mpeg2","420paldv"))
        a,b = map(int,spec["F"].split(":"))
        require(a > 0 and b > 0)
        for _ in range(N):
            require(r.readline(1024) == b"FRAME\n")
            chunk = r.read(SIZE)
            require(len(chunk) == SIZE)
            f.write(chunk)
    return dict(name=name, url=url, width=W, height=H, frames=N, fps=f"{a}/{b}", sha256=rd.sha(path))


def call(cmd):
    p = subprocess.run(list(map(str,cmd)), capture_output=True, timeout=240)
    if p.returncode or p.stderr:
        raise RuntimeError((cmd[:2],p.returncode,p.stderr[:200]))


def restore(exe, stream, dst):
    with TemporaryDirectory() as tmp:
        # Decode the complete packet alone, without any side files.
        path = Path(tmp)/"packet"
        path.write_bytes(stream.read_bytes())
        call([exe,"decode",path,dst])
    require(dst.stat().st_size == N*SIZE)
    return rd.sha(dst)


def exact(raw, tools):
    with TemporaryDirectory() as t:
        p = Path(t)
        streams = {}
        for exe,key in (("stock","stock"),("frontier","patched")):
            call([tools/exe,"encode-best",raw,p/key,*ARGS,0])
            streams[key]=rd.sha(p/key)
        require((p/"stock").read_bytes() == (p/"patched").read_bytes())
        h = rd.sha(raw)
        native = restore(tools/"stock", p/"patched", p/"native")
        portable = restore(tools/"portable", p/"patched", p/"portable")
        require((p/"native").read_bytes() == raw.read_bytes() == (p/"portable").read_bytes())
        return dict(original=h,native=native,portable=portable,bytes=(p/"stock").stat().st_size,**streams)


def sweep(info, tools, raw, q):
    rows=[]
    with TemporaryDirectory() as tmp:
        folder=Path(tmp)
        for family in ("stock","frontier","av1","hevc"):
            decoded={}
            paths={}
            def add(v,stream,out,settings):
                require(out.stat().st_size == N*SIZE and stream.stat().st_size > 0)
                metrics=rd.quality(info,raw,out,None,"",single_thread=True)
                item=dict(family=family,gal=v,q=settings,bytes=stream.stat().st_size,
                          stream=rd.sha(stream),decoded=rd.sha(out),psnr=metrics["psnr"],ssim=metrics["ssim"])
                if family=="frontier":
                    item["portable"]=restore(tools/"portable",stream,folder/f"portable-{v}")
                    require(item["decoded"]==item["portable"])
                if v in (13,14):
                    unpacked=folder/f"{family}-{v}.unpacked"
                    call([tools/"stock","unpack",stream,unpacked])
                    item["unpacked"]=rd.sha(unpacked)
                    require(unpacked.read_bytes()==paths[v-2].read_bytes() and decoded[v-2]==item["decoded"])
                rows.append(item)
                decoded[v]=item["decoded"]
                paths[v]=stream

            if family in ("stock","frontier"):
                exe=tools/family
                variants=[(5,"encode"),(9,"encode-rd"),(11,"encode-super")] if family=="stock" else [(11,"encode-frontier")]
                for v,mode in variants+[(12,"refine"),(13,"repack"),(14,"repack")]:
                    packet=folder/f"{family}-{v}.x"
                    output=folder/f"{family}-{v}.yuv"
                    if v==12:
                        call([tools/"stock",mode,paths[11],packet,raw])
                    elif v>=13:
                        call([tools/"stock",mode,paths[v-2],packet])
                    else:
                        call([exe,mode,raw,packet,*ARGS,q])
                    require(packet.read_bytes()[:4]==b"GAL"+bytes([v]))
                    restore(tools/"stock",packet,output)
                    add(v,packet,output,q)
            else:
                external="aom" if family=="av1" else "hevc"
                crf=SCALES[family][XQ.index(q)]
                packet=folder/family
                cmd=rd.encode_command(external,crf,info,raw,packet,"slow",None,single_thread=True,aom_lag=16)
                call(cmd)
                output=folder/(family+".yuv")
                decoder="libdav1d" if family=="av1" else "hevc"
                call(rd.FF+["-c:v",decoder,"-f",rd.FORMATS[external],"-i",packet]+rd.MAP+
                     ["-fps_mode","passthrough","-noautoscale","-pix_fmt","+yuv420p",
                      "-threads","1","-c:v","rawvideo","-f","rawvideo","-n",output])
                add(0,packet,output,crf)
    return rows


def measure(tools,work):
    sources=json.loads((work/"sources.json").read_text())
    require([s["name"] for s in sources]==list(NAMES))
    def run(pair):
        s,q=pair
        raw=work/(s["name"]+".yuv")
        require(rd.sha(raw)==s["sha256"] and raw.stat().st_size==N*SIZE)
        out=exact(raw,tools) if q==0 else sweep(s,tools,raw,q)
        save(work/f"{s['name']}-{q}.json",out)
        print(s["name"],q,"verified",flush=True)
        return out
    jobs=[(s,q) for s in sources for q in (0,*XQ)]
    with ThreadPoolExecutor(max_workers=2) as pool:
        parts=dict(zip([(s["name"],q) for s,q in jobs],pool.map(run,jobs)))
    clips=[dict(source=s,exact=parts[s["name"],0],points=[
        r for q in XQ for r in parts[s["name"],q]]) for s in sources]
    print(evaluate(clips))
    save(work/"evidence.json",dict(ffmpeg=rd.run(["ffmpeg","-version"]).splitlines()[0],clips=clips))


if __name__=="__main__":
    action,loc,dest=sys.argv[1:]
    folder=Path(dest).resolve()
    if action=="acquire":
        folder.mkdir()
        save(folder/"sources.json",[acquire(name,folder) for name in NAMES])
    elif action=="measure":
        measure(Path(loc).resolve(),folder)
    else:
        raise SystemExit("usage: run.py acquire|measure TOOL_DIR PRIVATE_DIR")
