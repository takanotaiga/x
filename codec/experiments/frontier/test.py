"""Analytic interpolation checks and codec CLI checks; synthetic inputs only."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess
import sys

from curve import measure, require, table, value


def curves():
    def points(ns, offset=0):
        return [dict(psnr=x+offset,bytes=n) for x,n in zip((30,32,34),ns)]
    a,b,c=points((10,20,40)),points((20,40,80)),points((10,40,160))
    require(table(a+points((10,30,80))+[dict(psnr=31,bytes=20)],"psnr")==[(30,10),(32,20),(34,40)])
    case=dict(stock=b,frontier=a,av1=c,hevc=b)
    # Two log-linear external curves cross at 32 dB. Over [30,34]
    # the lower external envelope has 3/4 more log2 bytes on average.
    r=measure(case,"psnr")
    require(r["advance"] and abs(r["ratio"]["stock"]-.5)<1e-12)
    require(abs(r["ratio"]["external"]-2**(-.75))<1e-12)
    for bad in (points((40,40,40)),points((2,4,8),3),points((2,4,8),5)):
        require(not measure({**case,"av1":bad},"psnr")["eligible"])
    try:
        value(table(a,"psnr"),29)
    except ValueError:
        return
    raise AssertionError("extrapolated")


def test(tool):
    curves()
    with TemporaryDirectory() as tmp:
        d=Path(tmp)
        def cli(exe,*args,ok=True):
            cmd=[tool/exe,*map(str,args)]
            result=subprocess.run(cmd,cwd=d,capture_output=True,timeout=45)
            require((result.returncode==0) if ok else (result.returncode==1 and result.stderr))
        for w,h,n in ((34,18,3),(64,64,9),(78,50,2)):
            data=bytes(((i%w)*19+3*(i//w)+7*(i%13)+t*23)%256 for t in range(n) for i in range(w*h*3//2))
            (d/"raw").write_bytes(data)
            args=["raw","coded",w,h,n]
            cli("frontier","encode-frontier",*args,0,ok=False)
            cli("frontier","encode-frontier",*args,256,ok=False)
            for q in (1,31,255):
                cli("frontier","encode-frontier",*args,q)
                packet=(d/"coded").read_bytes()
                require(packet[:4]==b"GAL\x0b" and packet[11]==q)
                cli("frontier","encode-frontier",*args,q)
                require((d/"coded").read_bytes()==packet)
                cli("stock","decode","coded","first")
                cli("portable","decode","coded","second")
                require((d/"first").stat().st_size==len(data))
                require((d/"first").read_bytes()==(d/"second").read_bytes())
                (d/"coded").write_bytes(packet[:-1]+bytes([packet[-1]^1]))
                cli("stock","decode","coded","damaged",ok=False)
            cli("stock","encode-super",*args,22)
            ref=(d/"coded").read_bytes()
            cli("frontier","encode-super",*args,22)
            require((d/"coded").read_bytes()==ref)
    print("Curve contract; 9 repeatable GAL11 cases, portable decodes, CRCs and Q rejection; stock CLI unchanged")


if __name__=="__main__":
    test(Path(sys.argv[1]).resolve())
