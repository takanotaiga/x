#!/usr/bin/env python3
"""One fixed development/validation ablation. No production codec changes."""
import argparse
import json
import math
import re
from pathlib import Path
import struct
import subprocess
import tempfile
import time
import zlib

from gab8_inputs import W,H,N,SIZE,extract
from near_audit import audit, read_header
from pairwise_near import compare_metric
from rd import put, quality, sha

ROOT = Path(__file__).resolve().parent
PLAN_SHA = 'fc1f31dd772b626325815b7c3d1454276c3d425c4169677dad2c09d8343aac16'
PARENT = ROOT/'heldout-near-plan.json'
MODES = ('stock','indexed_exact','indexed_bounded')
CODE = ('gab8.cpp','gab8.patch')


def load_plan():
    path = ROOT/'gab8-plan.json'
    if sha(path) != PLAN_SHA:
        raise ValueError('not the frozen experiment')
    p = json.loads(path.read_text())
    if sha(PARENT)!=p['parent_sha256'] or sha(ROOT/'gab8_inputs.py')!=p['inputs_sha256']:
        raise ValueError('input recipe changed')
    return p


def check_index(data,bound,mode):
    if len(data)<44 or data[:4]!=b'GAB8':
        raise ValueError('missing GAB8 header')
    w,h,n,b,m,k,a,c,end,crc = struct.unpack_from('<10I',data,4)
    if ((w,h,n,b,m,k)!=(W,H,N,bound,mode,6) or not 44==a<c<end==len(data)
            or zlib.crc32(data[:40])!=crc):
        raise ValueError('invalid index')
    for lo,hi in [(a,c),(c,end)]:
        pos=lo
        for _ in range(k):
            length,checksum = struct.unpack_from('<II',data,pos)
            body=data[pos+8:pos+8+length]
            if len(body)!=length or length<5 or zlib.crc32(body)!=checksum:
                raise ValueError('invalid picture packet')
            pos+=8+length
        if pos!=hi:
            raise ValueError('chunk length mismatch')
    return [a,c,end]


def run(args,deadline,expected=0):
    left=deadline-time.monotonic()
    if left<=0:
        raise TimeoutError('window budget exceeded')
    done=subprocess.run(list(map(str,args)),capture_output=True,timeout=min(90,left))
    if done.returncode!=expected:
        raise ValueError(f"{Path(args[0]).name} {args[1]}: unexpected status {done.returncode}")


def check_point(plan,mode,bound,raw,meta,bins,deadline):
    indexed=mode!='stock'
    number=int(mode=='indexed_bounded')
    encoder=bins['gab8' if indexed else 'stock']
    decoder=bins['portable' if indexed else 'stock-portable']
    key=mode+'-'+str(bound)
    stream=raw.parent/(key+'.bin')
    with tempfile.TemporaryDirectory(dir=raw.parent) as d:
        tmp=Path(d)
        repeated=tmp/'repeat'
        for target in [stream,repeated]:
            args=[encoder,'encode' if indexed else 'encode-near-mix',raw,target,W,H,N,bound]
            run(args+([number] if indexed else []),deadline)
        data=stream.read_bytes()
        if repeated.read_bytes()!=data:
            raise ValueError('nondeterministic stream')
        f=tmp/'native.yuv'
        g=tmp/'portable.yuv'
        run([encoder,'decode',stream,f],deadline)
        run([decoder,'decode',stream,g],deadline)
        recon=g.read_bytes()
        if f.read_bytes()!=recon:
            raise ValueError('native/portable decode mismatch')
        stats=audit(raw,g,W,H,N,bound)
        p=dict(mode=mode,bound=bound,bytes=len(data),encoded_sha256=sha(stream),
               decoded_sha256=sha(g),repeat_encode_identical=True,portable_decode_identical=True,
               sse=stats['sse'],peak=stats['peak'],
               frame_sse_peak=[[e['sse'],e['peak']] for e in stats['frames']])
        if stats['sse']:
            p.update(quality(meta,raw,g,None,None,single_thread=True))
            if abs(p['psnr']-stats['PSNR'])>1e-6:
                raise ValueError('independent PSNR mismatch')
        else:
            p['lossless']=True
        if not indexed:
            if read_header(stream)!=(8,W,H,N,bound):
                raise ValueError('wrong stock header')
            return p
        a,c,end = check_index(data,bound,number)
        seeks=[]
        for i in plan['validation_order']:
            dest=tmp/('frame-'+str(i))
            run([decoder,'frame',stream,dest,i],deadline)
            if dest.read_bytes()!=recon[i*SIZE:(i+1)*SIZE]:
                raise ValueError('random-access mismatch')
            seeks.append(i)
        # Corrupt just the selected chunk's sibling. The selected frame
        # must still decode; trying to read the corrupted chunk must fail.
        for offset,good,bad in [(a,11,0),(c,0,11)]:
            broken=tmp/('broken-'+str(good))
            broken.write_bytes(data[:offset+8]+bytes([data[offset+8]^1])+data[offset+9:])
            dest=tmp/('isolated-'+str(good))
            run([decoder,'frame',broken,dest,good],deadline)
            if dest.read_bytes()!=recon[good*SIZE:(good+1)*SIZE]:
                raise ValueError('unexpected sibling dependency')
            run([decoder,'frame',broken,tmp/('reject-'+str(bad)),bad],deadline,expected=1)
        p.update(chunk_offsets=[a,c,end],verified_seeks=seeks,sibling_corruption_isolated=True)
        return p


def comparisons(rows):
    result={}
    def points(mode,B):
        return [p for p in rows if p['mode']==mode and p['bound']<=B]
    x=points(MODES[2],4)
    for ref in MODES[:2]:
        controls=points(ref,4)
        r={'equal_bound_byte_delta_pct':{str(a['bound']):100*(a['bytes']/b['bytes']-1)
                                         for a,b in zip(x,controls)}}
        for key,max_bound in [('primary',2),('sensitivity',4)]:
            a,b=([p for p in arr if p['sse'] and p['bound']<=max_bound] for arr in (x,controls))
            r[key]={m:compare_metric(a,b,m) for m in ('psnr','ssim')} if a and b else {'status':'no finite interval'}
        result[ref]=r
    return result


def validate(p,doc):
    if (doc['plan_sha256']!=PLAN_SHA or list(doc['cases'])!=['development','validation']
            or doc['prototype_sha256']!={name:sha(ROOT/name) for name in CODE}):
        raise ValueError('different plan, case order, or prototype')
    if (set(doc['binary_sha256'])!={'stock','stock-portable','gab8','portable'}
            or not all(re.fullmatch('[0-9a-f]{64}',v) for v in doc['binary_sha256'].values())
            or doc['patched_cpp_sha256']!='e2c421137b41c706d2307b8233bc3f199ef6c86736d359c9d1129c7318c3ba7a'):
        raise ValueError('build identity missing or patched source changed')
    for name,record in doc['cases'].items():
        if record['raw_sha256']!=p['cases'][name]['raw_sha256']:
            raise ValueError('source mismatch')
        rows=record['points']
        if [(v['mode'],v['bound']) for v in rows]!=[(m,b) for b in p['bounds'] for m in MODES]:
            raise ValueError('missing or extra operating point')
        for v in rows:
            frames=v['frame_sse_peak']
            if (type(v['bytes']) is not int or v['bytes']<=0 or len(frames)!=N
                    or any(not re.fullmatch('[0-9a-f]{64}',v[k]) for k in ('encoded_sha256','decoded_sha256'))
                    or any(type(a) is not int or type(b) is not int for a,b in frames)
                    or (v['sse']==0)!=(v['decoded_sha256']==record['raw_sha256'])
                    or not v['repeat_encode_identical']
                    or not v['portable_decode_identical'] or v['sse']!=sum(a for a,_ in frames)
                    or v['peak']!=max(b for _,b in frames) or v['peak']>v['bound']
                    or any(b<0 or not b*b<=a<=SIZE*b*b for a,b in frames)):
                raise ValueError('sample or reproducibility check failed')
            if v['sse'] and (not math.isfinite(v['psnr']) or not math.isfinite(v['ssim'])
                    or abs(v['psnr']-10*math.log10(255**2*SIZE*N/v['sse']))>1e-6):
                raise ValueError('bad aggregate score')
            if v['mode']!='stock':
                a,c,end=v['chunk_offsets']
                if (not 44==a<c<end==v['bytes'] or not v['sibling_corruption_isolated']
                        or v['verified_seeks']!=p['validation_order']):
                    raise ValueError('bad random access audit')
                if v['mode']=='indexed_exact' and any(frames[i][0] for i in (0,5,6,11)):
                    raise ValueError('exact reference endpoint changed')
        if record['comparisons']!=comparisons(rows):
            raise ValueError('comparison mismatch')


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--verify',type=Path)
    parser.add_argument('--inputs',type=Path)
    parser.add_argument('--build',type=Path)
    parser.add_argument('--out',type=Path)
    args=parser.parse_args()
    plan=load_plan()
    if args.verify:
        validate(plan,json.loads(args.verify.read_text()))
        print('GAB8 coverage, frame audits, checks and comparisons verified.')
        return
    if not all((args.build,args.inputs,args.out)):
        parser.error('specify --verify or --build --inputs --out')
    if args.out.exists() and any(args.out.iterdir()):
        parser.error('require an empty output directory')
    build=args.build.resolve()
    if (sha(build/'xcodec.cpp')!=plan['gal8_cpp_sha256']
            or sha(build/'global_motion.h')!=plan['global_motion_sha256']
            or sha(build/'gab8.cpp')!=sha(ROOT/'gab8.cpp')):
        raise ValueError('unexpected source')
    bins={k:build/k for k in ('stock','stock-portable','gab8','portable')}
    doc=dict(plan_sha256=PLAN_SHA,prototype_sha256={name:sha(ROOT/name) for name in CODE},
             patched_cpp_sha256=sha(build/'gab8_impl.inc'),
             binary_sha256={k:sha(v) for k,v in bins.items()},cases={})
    for name in ('development','validation'):
        start=time.monotonic()
        deadline=start+720
        spec=plan['cases'][name]
        folder=args.out.resolve()/name
        folder.mkdir(parents=True)
        raw=folder/'ref.yuv'
        raw.write_bytes(extract(args.inputs,PARENT,spec))
        if sha(raw)!=spec['raw_sha256']:
            raise ValueError('crop digest mismatch')
        meta=dict(width=W,height=H,frames=N,fps=spec['fps'])
        rows=[]
        for q in plan['bounds']:
            for mode in MODES:
                while Path('/proc/meminfo').exists():
                    free=next(int(v.split()[1]) for v in Path('/proc/meminfo').read_text().splitlines()
                              if v.startswith('MemAvailable:'))
                    if free>=4096*1024:
                        break
                    if time.monotonic()>=deadline:
                        raise TimeoutError('memory guard exhausted')
                    time.sleep(5)
                row=check_point(plan,mode,q,raw,meta,bins,deadline)
                rows.append(row)
                put(folder/(mode+'-'+str(q)+'.json'),row)
                print(name,mode,q,row['bytes'],row['peak'],row.get('psnr'),row.get('ssim'),flush=True)
        if sha(raw)!=spec['raw_sha256'] or {k:sha(v) for k,v in bins.items()}!=doc['binary_sha256']:
            raise ValueError('source or binary changed')
        doc['cases'][name]=dict(raw_sha256=sha(raw),points=rows,comparisons=comparisons(rows),
                                elapsed_s=round(time.monotonic()-start,6))
    validate(plan,doc)
    put(args.out/'gab8-results.json',doc)


if __name__=='__main__':
    main()
