#!/usr/bin/env python3
"""Generated fixtures only, no external inputs."""
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import zlib

def require(ok, text):
    if not ok:
        raise ValueError(text)

def wrap(data):
    return struct.pack("<II", len(data), zlib.crc32(data)) + data

def header(raw, stage=11):
    p = b"GAF"+bytes([stage])+raw[4:12]
    return p + struct.pack("<I", zlib.crc32(p))

def insert(raw, grid):
    require(raw[:4] == b"GAL\x0b", "fixture requires GAL11")
    start = 16
    n = int.from_bytes(raw[8:11], "little")
    out = bytearray(header(raw))
    for i in range(n):
        if i % 8 == 1:
            out.extend(wrap(grid))
        length = struct.unpack_from("<I", raw, start)[0] + 8
        out.extend(raw[start:start+length])
        start += length
    require(start == len(raw), "unexpected GAL11 packet count")
    return bytes(out)

def run(*args, bad=False):
    p = subprocess.run(list(map(str,args)), capture_output=True, timeout=90)
    require(p.returncode == int(bad), (args,p.returncode,p.stderr.decode(errors="replace")))
    return p.stderr.decode()

def test(ref, opt, portable):
    with tempfile.TemporaryDirectory() as td:
        t = Path(td)
        (raw, keep, old, new, r, a, b, c, d, e, f, g, h, damaged, again, scalar) = (
            t/k for k in "raw keep old new r a b c d e f g h damaged again scalar".split())
        for w, ht, n, q, flat in ((32,32,1,24,True), (66,50,10,20,True), (74,38,11,28,False),
                                  (258,70,18,24,False)):
            raw.write_bytes(bytes(118 if flat else
                (x*x//6+7*y+20*int((x+4*k+y//4)%45<18)+23*p+((x+3*k)*y)%13) & 255
                for k in range(n) for p in range(3)
                for y in range(ht if not p else ht//2) for x in range(w if not p else w//2)))
            run(ref, "encode-super", raw, old, w, ht, n, q)
            run(opt, "encode-super", raw, new, w, ht, n, q)
            require(old.read_bytes() == new.read_bytes(), "legacy encoder")
            run(ref, "decode", old, r)
            run(opt, "decode", old, a)
            require(r.read_bytes() == a.read_bytes(), "legacy decoder")
            run(ref, "refine", old, b, raw)
            run(ref, "repack", b, c)
            run(ref, "decode", c, d)
            run(opt, "decode", c, e)
            require(d.read_bytes() == e.read_bytes(), "legacy GAL14")
            nodes=((w+255)//256+1)*((ht+255)//256+1)
            off = insert(old.read_bytes(), b"\x00")
            identity = insert(old.read_bytes(), b"\x01"+bytes(nodes*4))
            for stream in (off,identity):
                f.write_bytes(stream)
                run(opt, "decode", f, a)
                require(a.read_bytes() == r.read_bytes(), "identity filter applied twice")
                run(opt, "refine", f, g, raw)
                run(opt, "repack", g, h)
                run(opt, "decode", h, a)
                require(a.read_bytes() == d.read_bytes(), "identity changed display")
            signed = b"\x01"+b"".join(struct.pack("<hh", 7-5*i, 11*i-8) for i in range(nodes))
            f.write_bytes(insert(old.read_bytes(),signed))
            run(opt, "decode", f, a)
            run(portable, "decode", f, scalar)
            require(scalar.read_bytes()==a.read_bytes(), "signed interpolation")
            if not flat:
                require(a.read_bytes()!=r.read_bytes(),"nonzero GAF not applied")
            run(opt, "refine", f, g, raw)
            run(opt, "repack", g, h)
            run(portable, "unpack", h, again)
            require(again.read_bytes()==g.read_bytes(),"nonzero field lost")
            run(opt, "decode", g, e)
            run(portable, "decode", h, scalar)
            require(e.read_bytes()==scalar.read_bytes(),"nonzero field display")
            trace=run(opt,"encode-affine",raw,f,w,ht,n,q)
            run(opt,"encode-affine",raw,again,w,ht,n,q)
            require(f.read_bytes() == again.read_bytes(), "nondeterministic")
            if flat:
                require(f.read_bytes()==off,"flat did not select fallback")
            run(opt,"refine",f,g,raw)
            run(opt,"repack",g,h)
            run(portable,"unpack",h,again)
            require(again.read_bytes()==g.read_bytes(),"entropy inverse")
            raw.rename(keep)
            run(opt,"decode",g,e)
            run(portable,"decode",h,scalar)
            require(e.read_bytes()==scalar.read_bytes() and e.stat().st_size==keep.stat().st_size,
                    "standalone decode")
            keep.rename(raw)
            run(ref,"decode",h,e,bad=True)
            run(opt,"repack",f,e,bad=True)
            run(opt,"decode",h,h,bad=True)
            stream=h.read_bytes()
            for data in [stream[:8], stream[:-1], stream+b"0", header(stream,13)+stream[16:],
                         bytes([0])+stream[1:], stream[:-1]+bytes([stream[-1]^1])]:
                damaged.write_bytes(data)
                run(opt,"decode",damaged,e,bad=True)
            if n>1:
                k=24+int.from_bytes(off[16:20],"little")
                for packet in [wrap(b"\x02"),wrap(b"\x01"),wrap(b"\x00"+bytes(nodes*4)),
                               wrap(b"\x01"+struct.pack("<h",16385)+bytes(nodes*4-2)),
                               wrap(b"\x01"+struct.pack("<h",-16385)+bytes(nodes*4-2)),
                               wrap(b"\x01"+bytes(nodes*4-1)),wrap(b"\x00")[:-1]+b"\x01",
                               b"\xff"*8, bytes(8), wrap(signed)[:12]]:
                    damaged.write_bytes(off[:k]+packet+off[k+9:])
                    run(opt,"decode",damaged,e,bad=True)
            for w0,h0,n0 in [(30,32,1),(88,35,1),(128,128,65),(4098,32,1),(3840,2160,1),(1920,1080,26)]:
                x=bytearray(stream)
                x[4:11]=struct.pack("<HH",w0,h0)+n0.to_bytes(3,"little")
                damaged.write_bytes(header(x,14)+x[16:])
                run(opt,"decode",damaged,e,bad=True)
            print(w,ht,n,q, "OK", len(trace.splitlines()), "anchors")

if __name__ == "__main__":
    test(*(Path(a).resolve(strict=True) for a in sys.argv[1:]))

