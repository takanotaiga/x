#!/usr/bin/env python3
"""Post-result check: did bounded anchors reduce the gap on the same input?"""
import argparse
import json
import math
from pathlib import Path
import shutil
import subprocess
import time

from compare import estimate, frontier
from gab8_check import PARENT, ROOT, load_plan, validate
from gab8_inputs import W,H,N,SIZE,extract
from pairwise_near import compare_metric
from rd import FF, FORMATS, MAP, OUTPUT, encode_command, put, quality, sha

CHECK_SHA = 'f139045419b641af17bb90b7cbcdeb520456c3cf599fa40e8d2b3b697b190ac3'
MODES = ('stock','indexed_bounded')


def pinned():
    path = ROOT/'gab8-controls-plan.json'
    report = ROOT/'evidence'/'gab8-results.json'
    if sha(path) != CHECK_SHA:
        raise ValueError('comparator plan changed')
    plan = json.loads(path.read_text())
    if (sha(report)!=plan['candidate_report_sha256']
            or sha(ROOT/'gab8-plan.json')!=plan['candidate_plan_sha256']):
        raise ValueError('GAB8 evidence changed')
    data = json.loads(report.read_text())
    validate(load_plan(),data)
    selected = data['cases'][plan['case']]
    if selected['raw_sha256']!=plan['raw_sha256']:
        raise ValueError('candidate source differs')
    return plan,selected['points']


def joint(groups,control,metric):
    """Two matched-rate differences against one reference on *one* domain."""
    rows = {**groups,'control':control}
    curves = {k:frontier(g,metric) for k,g in rows.items()}
    lo = max(v[0][0] for v in curves.values())
    hi = min(v[-1][0] for v in curves.values())
    if not hi>lo:
        return {'status':'no three-way interval','pairwise_only':{
            name:compare_metric(rows[name],control,metric) for name in MODES}}
    knots = sorted({lo,hi}|{x for v in curves.values() for x,_ in v if lo<x<hi})
    means = {}
    for name in MODES:
        ratios = [math.log(estimate(curves[name],q)/estimate(curves['control'],q)) for q in knots]
        means[name] = sum((b-a)*(x+y)/2 for a,b,x,y in zip(
            knots,knots[1:],ratios,ratios[1:]))/(hi-lo)
    delta = {name:100*math.expm1(v) for name,v in means.items()}
    return {'range':[lo,hi], 'delta_pct_vs_control':delta,
            'stock_minus_bounded_percentage_points':delta['stock']-delta['indexed_bounded']}


def comparisons(plan,candidate,points):
    result = {}
    for c in plan['controls']:
        controls = [p for p in points if p['encoder']==c]
        if not all(p['status']=='ok' and p.get('sse') for p in controls):
            result[c]={'status':'incomplete or exact; unranked'}
            continue
        result[c]={}
        for section,limit in [('primary',2),('sensitivity',4)]:
            groups={m:[p for p in candidate if p['mode']==m and p['bound']<=limit and p['sse']]
                    for m in MODES}
            result[c][section]={k:joint(groups,controls,k) for k in ['psnr','ssim']}
    return result


def commands(c,q,plan):
    meta = dict(width=W,height=H,frames=N,fps=plan['fps'])
    enc = encode_command(c,q,meta,'INPUT','STREAM','slow',None,single_thread=True,aom_lag=35)
    dec = FF + ['-f',FORMATS[c],'-i','STREAM']+MAP+OUTPUT+[
        '-threads','1','-f','rawvideo','-n','OUTPUT']
    return enc,dec


def execute(args,paths,deadline,seconds):
    t=time.monotonic()
    if deadline<=t:
        raise TimeoutError
    subprocess.run([str(paths.get(k,k)) for k in args],capture_output=True,check=True,
                   timeout=min(seconds,deadline-t))
    return round(time.monotonic()-t,6)


def measure(c,q,plan,raw,deadline):
    enc,dec=commands(c,q,plan)
    key=f'{c}-{q}'
    stream=raw.parent/(key+'.'+FORMATS[c])
    decoded=raw.parent/(key+'.yuv')
    paths={'INPUT':raw,'STREAM':stream,'OUTPUT':decoded}
    row=dict(encoder=c,q=q,encode=enc,decode=dec)
    stage='memory guard'
    try:
        while Path('/proc/meminfo').exists():
            free=next(int(line.split()[1]) for line in Path('/proc/meminfo').read_text().splitlines()
                      if line.startswith('MemAvailable:'))
            if free>=4096*1024:
                break
            if time.monotonic()>=deadline:
                raise TimeoutError
            time.sleep(5)
        stage='encode'
        row['encode_s']=execute(enc,paths,deadline,120)
        row.update(encoded_sha256=sha(stream),bytes=stream.stat().st_size)
        stage='decode'
        row['decode_s']=execute(dec,paths,deadline,30)
        stage='sample audit'
        a,b=raw.read_bytes(),decoded.read_bytes()
        if len(a)!=len(b) or len(b)!=N*SIZE or not row['bytes']:
            raise ValueError('bad stream or sample count')
        frames=[]
        for i in range(N):
            x,y=i*SIZE,(i+1)*SIZE
            frame=[abs(u-v) for u,v in zip(a[x:y],b[x:y])]
            frames.append([sum(e*e for e in frame),max(frame)])
        row.update(decoded_sha256=sha(decoded),frame_sse_peak=frames,
                   sse=sum(s for s,_ in frames),peak=max(p for _,p in frames))
        if row['sse']:
            stage='metrics'
            meta=dict(width=W,height=H,frames=N,fps=plan['fps'])
            row.update(quality(meta,raw,decoded,None,None,single_thread=True))
            if abs(10*math.log10(255**2*SIZE*N/row['sse'])-row['psnr'])>1e-6:
                raise ValueError('PSNR disagreement')
        else:
            row['lossless']=True
        row['status']='ok'
    except (TimeoutError,subprocess.TimeoutExpired):
        row.update(status='timeout',stage=stage)
    except (subprocess.CalledProcessError, ValueError, OSError):
        row.update(status='failed',stage=stage)
    return row


def verify(plan,candidate,doc):
    if doc['plan_sha256']!=CHECK_SHA or doc['raw_sha256']!=plan['raw_sha256']:
        raise ValueError('unexpected input')
    expected=[(k,q) for k,levels in plan['controls'].items() for q in levels]
    if expected!=[(p['encoder'],p['q']) for p in doc['points']]:
        raise ValueError('changed comparator set')
    for p in doc['points']:
        if (p['encode'],p['decode'])!=commands(p['encoder'],p['q'],plan):
            raise ValueError('inconsistent command')
        if p['status'] in ('timeout','failed'):
            continue
        frames=p['frame_sse_peak']
        if (p['status']!='ok' or p['bytes']<=0 or len(frames)!=N
                or p['sse']!=sum(s for s,_ in frames) or p['peak']!=max(k for _,k in frames)
                or (p['sse']==0)!=(p['decoded_sha256']==doc['raw_sha256'])
                or any(not 0<=k<=255 or not k*k<=s<=SIZE*k*k for s,k in frames)):
            raise ValueError('inconsistent audit')
        if p['sse'] and (not math.isfinite(p['psnr']) or not math.isfinite(p['ssim'])
                or abs(p['psnr']-10*math.log10(255**2*N*SIZE/p['sse']))>1e-6):
            raise ValueError('inconsistent quality')
    if comparisons(plan,candidate,doc['points'])!=doc['comparisons']:
        raise ValueError('rate deltas do not reproduce')


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--verify',type=Path)
    parser.add_argument('--inputs',type=Path)
    parser.add_argument('--out',type=Path)
    args=parser.parse_args()
    plan,candidate=pinned()
    if args.verify:
        verify(plan,candidate,json.loads(args.verify.read_text()))
        print('Verified frozen candidate, control flags, scores and common intervals.')
        return
    if not args.inputs or not args.out or args.out.exists():
        parser.error('specify --verify or --inputs and an unused --out path')
    start=time.monotonic()
    args.out.mkdir(parents=True)
    raw=args.out.resolve()/'ref.yuv'
    raw.write_bytes(extract(args.inputs,PARENT,load_plan()['cases'][plan['case']]))
    if sha(raw)!=plan['raw_sha256']:
        raise ValueError('source changed')
    tool=Path(shutil.which('ffmpeg'))
    doc=dict(plan_sha256=CHECK_SHA,raw_sha256=sha(raw),ffmpeg_sha256=sha(tool),points=[])
    for codec,levels in plan['controls'].items():
        for q in levels:
            print('Encoding control',codec,q,flush=True)
            row=measure(codec,q,plan,raw,start+600)
            doc['points'].append(row)
            print(row['status'],row.get('bytes'),row.get('psnr'),row.get('ssim'),flush=True)
    if sha(raw)!=doc['raw_sha256'] or sha(tool)!=doc['ffmpeg_sha256']:
        raise ValueError('source or ffmpeg changed while testing')
    doc['elapsed_s']=round(time.monotonic()-start,6)
    doc['comparisons']=comparisons(plan,candidate,doc['points'])
    verify(plan,candidate,doc)
    put(args.out/'gab8-controls.json',doc)


if __name__=='__main__':
    main()
