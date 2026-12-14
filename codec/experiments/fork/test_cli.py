"""Fast codec boundary tests; no benchmark media needed."""
from pathlib import Path
from random import Random
from subprocess import run, PIPE
from tempfile import TemporaryDirectory
from sys import argv

def cli(exe, *args, ok=True):
    result=run([exe,*args],stdout=PIPE,stderr=PIPE,timeout=60)
    assert (result.returncode == 0) if ok else (result.returncode == 1), (args,result.stderr)
    return result

def main(stock,fork,portable):
    rng=Random(710)
    with TemporaryDirectory() as tmp:
        d=Path(tmp)
        raw=d/'source'
        stream=d/'stream'
        out=d/'decoded'
        for w,h,n in [(2,2,1),(2,8,7),(34,38,4),(62,48,3),(64,66,1)]:
            length=w*h*n*3//2
            for buf in [rng.randbytes(length), (bytes([0,255,0,127,128,255,1,254])*length)[:length],
                        bytes((i>>2)&255 for i in range(length)),bytes(length)]:
                raw.write_bytes(buf)
                dims=list(map(str,(w,h,n)))
                cli(fork,'encode-fork',raw,stream,*dims,'0')
                assert stream.read_bytes()[:4]==b'GAL\xf1'
                cli(stock,'decode',stream,out,ok=False)
                for exe in (fork,portable):
                    cli(exe,'decode',stream,out)
                    assert out.read_bytes()==buf
        b=stream.read_bytes()
        for corrupt in [b[:3],b[:15],b[:-1],b+bytes(1),b[:17]+bytes((b[17]^1,))+b[18:],
                        b[:-1]+bytes((b[-1]^1,))]:
            stream.write_bytes(corrupt)
            cli(fork,'decode',stream,out,ok=False)
        cli(fork,'encode-fork',raw,stream,*dims,'1',ok=False)
        cli(fork,'encode-fork',raw,stream,'3','4','1','0',ok=False)
        cli(fork,'encode-fork',raw,stream,'64','66','2','0',ok=False)
        cli(fork,'encode-fork',raw,raw,*dims,'0',ok=False)
        print('20 exact streams; each native + portable; invalid CLI and corruption rejected')

if __name__=='__main__':
    if not __debug__: raise SystemExit('run without -O')
    main(*argv[1:])
