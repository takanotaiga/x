"""Development screen, single worker. Expects binaries stock, fork-final and portable."""
import hashlib
import json
import math
import resource
import struct
import subprocess
import sys
import zlib
from pathlib import Path
from tempfile import TemporaryDirectory

HERE=Path(__file__).resolve().parent
sys.path.insert(0,str(HERE.parent / 'ring-cdf'))
from stimulus import scene, W, H, FRAMES, FAMILIES

def sha(data):
    return hashlib.sha256(data).hexdigest()


def child(args,cwd):
    proc=subprocess.run(args,cwd=cwd,capture_output=True,timeout=120)
    assert proc.returncode==0,(args,proc.returncode,proc.stderr[:500])
    return proc


def inspect(data,w,h,n):
    assert data[:3]==b'GAL' and data[4:12]==struct.pack('<HHI',w,h,n)
    assert zlib.crc32(data[:12])==int.from_bytes(data[12:16],'little')
    cursor=16
    packets=[]
    for _ in range(n):
        count,crc=struct.unpack_from('<II',data,cursor)
        cursor+=8
        assert count>=5 and cursor+count<=len(data)
        assert zlib.crc32(data[cursor:cursor+count])==crc
        cursor+=count
        packets.append(count)
    assert cursor==len(data)
    return packets


def gale(raw,w,h,n,tools,method):
    assert len(raw)==w*h*n*3//2
    candidate=method=='fork'
    exe=tools/('fork-final' if candidate else 'stock')
    mode='encode-fork' if candidate else 'encode-best'
    with TemporaryDirectory() as encode:
        Path(encode,'source').write_bytes(raw)
        child([exe,mode,'source','video.x',str(w),str(h),str(n),'0'],encode)
        stream=Path(encode,'video.x').read_bytes()
        packets=inspect(stream,w,h,n)
        assert stream[3] in ((241,) if candidate else (1,2,4,7,10))
    decoded=[]
    for decoder in ([exe,tools/'portable'] if candidate else [exe]):
        with TemporaryDirectory() as decode:
            Path(decode,'video.x').write_bytes(stream)
            child([decoder,'decode','video.x','restored'],decode)
            observed=Path(decode,'restored').read_bytes()
            assert observed==raw
            decoded.append(sha(observed))
    return dict(profile=stream[3],bytes=len(stream),stream=sha(stream),packets=packets,decodes=decoded)


def score(rows):
    ratios=[r['fork']['bytes']/r['best']['bytes'] for r in rows]
    mean=math.exp(sum(map(math.log,ratios))/len(rows))
    total=sum(r['fork']['bytes'] for r in rows)/sum(r['best']['bytes'] for r in rows)
    families=sum(all(v<1 for v,r in zip(ratios,rows) if r['family']==f) for f in FAMILIES)
    ok=mean<=.98 and total<=.995 and families>=3 and max(ratios)<=1.015
    return dict(geomean=mean,sum_ratio=total,worst=max(ratios),both_seeds_win=families,advance=ok)


def main(tools,seeds,out):
    cap=4*1024**3
    resource.setrlimit(resource.RLIMIT_AS,(cap,cap))
    runs=json.loads(seeds.read_text())
    assert len(set(runs))==len(runs)==2 and all(0<int(s)<2**63 for s in runs)
    rows=[]
    for s in runs:
        for family in FAMILIES:
            raw=scene(family,int(s))
            row=dict(seed=s,family=family,source=sha(raw))
            for method in ('best','fork'):
                row[method]=gale(raw,W,H,FRAMES,tools,method)
            print(family,row['best']['bytes'],row['fork']['bytes'],flush=True)
            rows.append(row)
    print(score(rows))
    with out.open('x') as f:
        json.dump(dict(results=rows,summary=score(rows)),f,indent=2)
        f.write('\n')


if __name__=='__main__':
    if not __debug__: raise SystemExit('run without -O')
    main(*(Path(p).resolve() for p in sys.argv[1:]))
