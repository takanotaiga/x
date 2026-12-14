"""Five Xiph I420 prefixes, offline encode/decode after explicit acquisition."""
import json
import math
import resource
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from tempfile import TemporaryDirectory
from urllib.request import Request, urlopen

from screen import HERE, child, gale, score, sha

NAMES=('akiyo','bus','coastguard','foreman','mobile')
W,H,N=352,288,8
SIZE=W*H*3//2
FF=['ffmpeg','-nostdin','-v','error','-xerror','-hide_banner','-threads','1','-filter_threads','1']
OUT=['-map','0:v:0','-an','-sn','-dn','-map_metadata','-1',
     '-fps_mode','passthrough','-noautoscale','-pix_fmt','+yuv420p']
METHODS={
 'av1':('obu','libdav1d','-c:v libaom-av1 -threads 1 -cpu-used 3 -b:v 0 -row-mt 1 -lag-in-frames 35 -crf 0'),
 'hevc':('hevc','hevc','-c:v libx265 -preset slow -x265-params lossless=1:pools=none:frame-threads=1:log-level=error:info=0'),
 'ffv1':('matroska','ffv1','-c:v ffv1 -threads 1 -level 3 -coder 2 -context 1 -g 120 -slices 4 -slicecrc 1 -fflags +bitexact -flags:v +bitexact'),
 'avc':('h264','h264','-c:v libx264 -threads 1 -preset veryslow -qp 0 -x264-params threads=1 -bsf:v filter_units=remove_types=6')
}


def get(name,work):
    url=f'https://media.xiph.org/video/derf/y4m/{name}_cif.y4m'
    limit=SIZE*N+8192
    req=Request(url,headers={'Range':f'bytes=0-{limit-1}','Accept-Encoding':'identity'})
    with urlopen(req,timeout=30) as resp:
        if resp.status==206: assert resp.headers['Content-Range'].startswith('bytes 0-')
        else: assert resp.status==200
        head=resp.readline(2048)
        assert head.startswith(b'YUV4MPEG2 ') and head.endswith(b'\n')
        info={s[0]:s[1:] for s in head.decode('ascii').strip().split()[1:]}
        assert info['W']==str(W) and info['H']==str(H)
        assert info.get('C','420jpeg') in ('420','420mpeg2','420jpeg','420paldv')
        clip=bytearray()
        for _ in range(N):
            assert resp.readline(768)==b'FRAME\n'
            data=resp.read(SIZE)
            assert len(data)==SIZE
            clip.extend(data)
    source=work/(name+'.i420')
    with source.open('xb') as f:
        f.write(clip)
    n,d=map(int,info['F'].split(':'))
    assert n>0 and d>0
    return dict(name=name,sha256=sha(clip),fps=f'{n}/{d}',url=url)


def external(raw,fps,k):
    container,decoder,opts=METHODS[k]
    inp=['-f','rawvideo','-pixel_format','yuv420p','-video_size',f'{W}x{H}','-framerate',fps,'-i','source']
    with TemporaryDirectory() as encode:
        Path(encode,'source').write_bytes(raw)
        c=child(FF+inp+OUT+opts.split()+['-f',container,'-n','stream'],encode)
        assert not c.stderr,c.stderr[:200]
        stream=Path(encode,'stream').read_bytes()
        assert stream
    with TemporaryDirectory() as decode:
        Path(decode,'stream').write_bytes(stream)
        c=child(FF+['-c:v',decoder,'-f',container,'-i','stream']+OUT+
                ['-threads','1','-c:v','rawvideo','-f','rawvideo','-n','restored'],decode)
        assert not c.stderr,c.stderr[:200]
        decoded=Path(decode,'restored').read_bytes()
        assert decoded==raw
        record=dict(stream=sha(stream),bytes=len(stream),decodes=[sha(decoded)])
        if k=='ffv1':
            p=child(['ffprobe','-v','error','-threads','1','-f',container,'-i','stream',
                     '-show_entries','stream=codec_name,width,height,pix_fmt,extradata_size:packet=size',
                     '-of','json'],decode)
            assert not p.stderr
            probe=json.loads(p.stdout)
            packets=[int(a['size']) for a in probe['packets']]
            st,=probe['streams']
            assert len(packets)==N and all(size>0 for size in packets)
            assert (st['width'],st['height'],st['pix_fmt'],st['codec_name'])==(W,H,'yuv420p','ffv1')
            extra=int(st['extradata_size'])
            assert extra>0
            record.update(bytes=sum(packets)+extra,packets=packets,extradata=extra,container=len(stream))
        return record


def case(info,tools,work):
    name=info['name']
    raw=(work/(name+'.i420')).read_bytes()
    assert sha(raw)==info['sha256']
    row=dict(info)
    for k in ('best','fork',*METHODS):
        z=gale(raw,W,H,N,tools,k) if k in ('best','fork') else external(raw,info['fps'],k)
        row[k]=z
        print(name,k,z['bytes'],flush=True)
    save(work/(name+'.json'),row)
    return row


def save(path,v):
    with path.open('x') as fp:
        json.dump(v,fp,indent=2)
        fp.write('\n')


def summarize(rows):
    rel=[r['fork']['bytes']/r['best']['bytes'] for r in rows]
    vs=[r['fork']['bytes']/min(r[m]['bytes'] for m in METHODS) for r in rows]
    mean=math.exp(sum(map(math.log,rel))/len(rel))
    total=sum(r['fork']['bytes'] for r in rows)/sum(r['best']['bytes'] for r in rows)
    passed=mean<=.98 and total<=.99 and sum(z<1 for z in rel)>=4 and max(rel)<=1.01 and max(vs)<1
    return dict(geomean=mean,sum_ratio=total,worst=max(rel),wins=sum(z<1 for z in rel),
                external_wins=sum(z<1 for z in vs),advance=passed)


def main(action,tools,work):
    cap=4*1024**3
    resource.setrlimit(resource.RLIMIT_AS,(cap,cap))
    assert score(json.loads((HERE/'development.json').read_text())['results'])['advance']
    if action=='acquire':
        work.mkdir()
        save(work/'sources.json',[get(name,work) for name in NAMES])
        return
    assert action=='measure'
    sources=json.loads((work/'sources.json').read_text())
    assert [m['name'] for m in sources]==list(NAMES)
    with ThreadPoolExecutor(max_workers=2) as pool:
        rows=list(pool.map(lambda s:case(s,tools,work),sources))
    print(summarize(rows))
    save(work/'transfer.json',dict(results=rows,summary=summarize(rows)))


if __name__=='__main__':
    if not __debug__: raise SystemExit('run without -O')
    main(sys.argv[1],Path(sys.argv[2]).resolve(),Path(sys.argv[3]).resolve())
