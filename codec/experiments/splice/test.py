"""CLI roundtrips on synthetic inputs; no external media."""
import sys
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess


def require(ok):
    if not ok:
        raise ValueError("Splice CLI check failed")


def invoke(*args,bad=False):
    p=subprocess.run(list(map(str,args)),capture_output=True,text=True,timeout=90)
    if p.returncode!=int(bad) or (bad and not p.stderr.startswith("xcodec: ")) or (not bad and p.stderr):
        raise RuntimeError((args[:2],p.stderr[:500]))


def test(tools):
    splice=tools/"splice"
    for w,h,n,q in ((32,32,1,14),(36,44,2,1),(84,76,6,50),(128,96,17,22),(160,112,19,34)):
        with TemporaryDirectory() as tmp:
            d=Path(tmp)
            src=d/"raw"
            src.write_bytes(bytes(((i%w)+(i//w)^((i+t*7)//13))*17%256
                                  for t in range(n) for i in range(w*h*3//2)))
            invoke(splice,"encode-super",src,d/"11",w,h,n,q)
            invoke(splice,"refine",d/"11",d/"12",src)
            for a,b in (("11","13"),("12","14")):
                invoke(splice,"repack",d/a,d/b)
                invoke(splice,"unpack",d/b,d/"unpack")
                require((d/a).read_bytes()==(d/"unpack").read_bytes())
                invoke(splice,"decode",d/a,d/"base")
                invoke(splice,"decode",d/b,d/"packed")
                invoke(tools/"portable","decode",d/b,d/"portable")
                require((d/"base").stat().st_size==src.stat().st_size)
                require((d/"base").read_bytes()==(d/"packed").read_bytes()==(d/"portable").read_bytes())
            invoke(tools/"stock","decode",d/"14",d/"reject",bad=True)
            data=(d/"14").read_bytes()
            for bad in (data[:19],data[:-1],data+b"!",data[:25]+bytes([data[25]^1])+data[26:]):
                (d/"bad").write_bytes(bad)
                invoke(splice,"decode",d/"bad",d/"reject",bad=True)
            invoke(splice,"encode-super",src,d/"reject",w,h,n,0,bad=True)
            invoke(splice,"encode-super",src,d/"reject",w-2,h,n,q,bad=True)
            print("verified",w,h,n,q)


if __name__=="__main__":
    test(Path(sys.argv[1]).resolve())
