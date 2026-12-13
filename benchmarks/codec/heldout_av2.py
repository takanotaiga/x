#!/usr/bin/env python3
"""Reproduce or verify the pre-registered, time-limited GAL8/AV2 micro-test."""
import argparse
import hashlib
import json
import math
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import time

from external import commands as external_commands
from heldout_av2_inputs import W, H, N, SAMPLES, cases
from near_audit import read_header
from pairwise_near import compare_metric
from rd import put, raw_input, sha

PLAN_SHA = '914065a209775109f7ac1b1d287ba1f14900676a7c5050201ea34494d0054d42'
ROOT = Path(__file__).resolve().parent
PARENT = ROOT/'heldout-near-plan.json'
MAX_SECONDS = 1500


def load_plan():
    file = ROOT/'heldout-av2-plan.json'
    if sha(file) != PLAN_SHA:
        raise ValueError('AV2 protocol changed')
    plan = json.loads(file.read_text())
    if sha(PARENT) != plan['parent_plan_sha256']:
        raise ValueError('parent protocol changed')
    if any(sha(ROOT/file) != digest for file, digest in plan['input_code_sha256'].items()):
        raise ValueError('input extraction code changed')
    return plan


def schedule(plan):
    return ([('x', b) for b in plan['candidate']['bounds']]
            + [('av2', q) for q in plan['av2']['qp_order']])


def commands(codec, q, meta):
    if codec == 'x':
        return (['X','encode-near-mix','INPUT','STREAM',W,H,N,q],
                ['X','decode','STREAM','OUTPUT'])
    return external_commands('av2', meta, q, None, 9, 1, 'reference')


def audit(reference, decoded):
    if len(reference) != SAMPLES or len(decoded) != SAMPLES:
        raise ValueError('incorrect decoded sample count')
    frame_size = SAMPLES // N
    frames = []
    for i in range(N):
        a, b = i*frame_size, (i+1)*frame_size
        hist = [0]*256
        for x, y in zip(reference[a:b], decoded[a:b]):
            hist[abs(x-y)] += 1
        frames.append([sum(k*k*n for k,n in enumerate(hist)),max(k for k,n in enumerate(hist) if n)])
    return dict(frame_sse_peak=frames, sse=sum(p[0] for p in frames), peak=max(p[1] for p in frames))


def comparisons(points):
    result = {}
    for section, bound in [('primary',2), ('sensitivity',4)]:
        rows = [p for p in points if p['encoder'] == 'av2' or p['q'] <= bound]
        if any(p['status'] != 'ok' for p in rows):
            result[section] = {'status':'incomplete; unranked'}
            continue
        x, av2 = [[p for p in rows if p['encoder'] == c and p['sse']] for c in ('x','av2')]
        if not x or not av2:
            result[section] = {'status':'no finite comparison'}
            continue
        result[section] = {m: compare_metric(x, av2, m) for m in ('psnr','ssim')}
    return result


def execute(command, paths, deadline, limit):
    timeout = min(limit, deadline-time.monotonic())
    if timeout <= 0:
        raise TimeoutError
    args = [str(paths.get(k, k)) for k in command]
    return subprocess.run(args, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE,
                          check=True, timeout=timeout, text=True)


def scores(meta, source, decoded, deadline):
    graph = ('[0:v]split=2[r][s];[1:v]split=2[d][e];'
             '[d][r]psnr=shortest=1:repeatlast=0[p];[e][s]ssim=shortest=1:repeatlast=0[t]')
    command = ['ffmpeg','-nostdin','-nostats','-hide_banner','-xerror','-threads','1']
    command += raw_input(meta,source) + raw_input(meta,decoded)
    command += ['-filter_complex_threads','1','-filter_complex',graph,
                '-map','[p]','-map','[t]','-f','null','-']
    msg = execute(command, {}, deadline, 30).stderr
    psnr = re.search(r'\bPSNR y:.*? average:(\S+)', msg)
    ssim = re.search(r'\bSSIM Y:.*? All:(\S+)', msg)
    if not psnr or not ssim:
        raise ValueError('quality metrics missing')
    return dict(psnr=float(psnr[1]), ssim=float(ssim[1]))


def wait_for_memory(deadline):
    meminfo = Path('/proc/meminfo')
    while meminfo.exists():
        free = next(int(line.split()[1]) for line in meminfo.read_text().splitlines()
                    if line.startswith('MemAvailable:'))
        if free >= 4096*1024:
            return
        left = deadline-time.monotonic()
        if left <= 0:
            raise TimeoutError
        time.sleep(min(left, 5))


def measure(codec, q, meta, raw, bins, deadline):
    enc, dec = commands(codec,q,meta)
    dest = raw.parent/f'{codec}-{q}.bin'
    row = dict(encoder=codec,q=q,encode=enc,decode=dec)
    stage = 'guard'
    start = time.monotonic()
    try:
        wait_for_memory(deadline)
        with tempfile.TemporaryDirectory(dir=raw.parent) as folder:
            coded, decoded = Path(folder)/'coded', Path(folder)/'decoded.yuv'
            paths = {**bins,'INPUT':raw,'STREAM':coded,'OUTPUT':decoded}
            stage = 'encode'
            t = time.monotonic()
            execute(enc, paths, deadline, 180)
            row.update(encode_s=round(time.monotonic()-t,6), bytes=coded.stat().st_size,
                       encoded_sha256=sha(coded))
            if row['bytes'] <= 0:
                raise ValueError('empty stream')
            if codec == 'x' and read_header(coded) != (8,W,H,N,q):
                raise ValueError('incorrect candidate header')
            stage = 'decode'
            t = time.monotonic()
            execute(dec, paths, deadline, 30)
            row.update(decode_s=round(time.monotonic()-t,6),decoded_sha256=sha(decoded))
            stage = 'audit'
            row.update(audit(raw.read_bytes(), decoded.read_bytes()))
            if codec == 'x' and row['peak'] > q:
                raise ValueError('candidate bound exceeded')
            if row['sse']:
                stage = 'metrics'
                row.update(scores(meta,raw,decoded,deadline))
                if (not math.isfinite(row['ssim']) or not math.isfinite(row['psnr'])
                        or abs(row['psnr'] - 10*math.log10(255**2*SAMPLES/row['sse'])) > 1e-6):
                    raise ValueError('quality verification failed')
            else:
                row['lossless'] = True
            coded.replace(dest)
            row['status'] = 'ok'
    except (subprocess.TimeoutExpired, TimeoutError):
        row.update(status='timeout', stage=stage)
    except subprocess.CalledProcessError as exc:
        row.update(status='command error',stage=stage,returncode=exc.returncode)
    except (ValueError, OSError) as exc:
        row.update(status='validation error',stage=stage,reason=str(exc) if isinstance(exc, ValueError)
                   else 'missing or inaccessible output')
    row['elapsed_s'] = round(time.monotonic()-start,6)
    return row


def verified_digests(plan):
    return {'X':plan['candidate']['binary_sha256'], **plan['av2']['binary_sha256']}


def validate(plan, report):
    if report['plan_sha256'] != PLAN_SHA or set(report['cases']) != set(plan['cases']):
        raise ValueError('unverified protocol or sources')
    tools = report['binary_sha256']
    if set(tools) != {'avmenc', 'avmdec', 'X', 'ffmpeg'}:
        raise ValueError('missing binary')
    if not all(re.fullmatch('[0-9a-f]{64}', v) for v in tools.values()):
        raise ValueError('invalid binary digest')
    matched = all(tools[k] == v for k,v in verified_digests(plan).items())
    if matched != report['pinned_binaries']:
        raise ValueError('binary identity mismatch')
    for name, doc in report['cases'].items():
        spec = plan['cases'][name]
        if doc['raw_sha256'] != spec['raw_sha256'] or doc['fps'] != spec['fps']:
            raise ValueError('changed source')
        if [(p['encoder'],p['q']) for p in doc['points']] != schedule(plan):
            raise ValueError('incomplete or reordered ladder')
        meta = dict(width=W,height=H,frames=N,fps=doc['fps'])
        for p in doc['points']:
            if (p['encode'],p['decode']) != commands(p['encoder'],p['q'],meta):
                raise ValueError('wrong flags')
            if p['status'] != 'ok':
                if (p['status'] not in ('timeout','command error','validation error')
                        or p['stage'] not in ('guard','encode','decode','audit','metrics')):
                    raise ValueError('bad failure record')
                continue
            frames = p['frame_sse_peak']
            if (type(p['bytes']) is not int or p['bytes'] <= 0
                    or any(not re.fullmatch('[0-9a-f]{64}', p[k]) for k in ('decoded_sha256','encoded_sha256'))
                    or len(frames) != N or sum(a for a,_ in frames) != p['sse']
                    or max(b for _,b in frames) != p['peak']
                    or any(type(a) is not int or type(b) is not int or not 0 <= b <= 255
                           or not b*b <= a <= SAMPLES//N*b*b for a,b in frames)):
                raise ValueError('bad sample audit')
            if p['encoder'] == 'x' and p['peak'] > p['q']:
                raise ValueError('bound violated')
            if (not p['sse']) != (p['decoded_sha256'] == doc['raw_sha256']):
                raise ValueError('decode hash inconsistent with SSE')
            if bool(p.get('lossless')) != (p['sse'] == 0):
                raise ValueError('bad exact-point label')
            if p['sse'] and (not all(math.isfinite(p[k]) for k in ('psnr','ssim'))
                              or abs(p['psnr']-10*math.log10(255**2*SAMPLES/p['sse'])) > 1e-6):
                raise ValueError('invalid quality')
        if comparisons(doc['points']) != doc['comparisons']:
            raise ValueError('comparison mismatch')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--verify', type=Path)
    parser.add_argument('--inputs',type=Path)
    parser.add_argument('--out',type=Path)
    parser.add_argument('--xcodec',type=Path)
    parser.add_argument('--avm-bin-dir',type=Path)
    parser.add_argument('--allow-rebuild',action='store_true',
                        help='allow changed executable hashes; label the report as such')
    args = parser.parse_args()
    plan = load_plan()
    if args.verify:
        validate(plan,json.loads(args.verify.read_text()))
        print('Protocol, digests, command flags, audits and comparisons verified.')
        return
    if not all((args.inputs,args.out,args.xcodec,args.avm_bin_dir)):
        parser.error('provide --verify or --inputs, --out, --xcodec and --avm-bin-dir')
    if args.out.exists() and any(args.out.iterdir()):
        parser.error('use a fresh, empty work directory')
    bins = {'X':args.xcodec.resolve(),'ffmpeg':Path(shutil.which('ffmpeg')),
            **{k:(args.avm_bin_dir/k).resolve() for k in ('avmenc','avmdec')}}
    identities = {k:sha(p) for k,p in bins.items()}
    pinned = all(identities[k] == v for k,v in verified_digests(plan).items())
    if not pinned and not args.allow_rebuild:
        parser.error('binary hashes differ; use --allow-rebuild for a separate reproduction')
    start = time.monotonic()
    report = dict(plan_sha256=PLAN_SHA, binary_sha256=identities, pinned_binaries=pinned, cases={})
    out = args.out.resolve()
    for name,fps,raw in cases(args.inputs,PARENT,plan):
        folder = out/name
        folder.mkdir(parents=True)
        (folder/'ref.yuv').write_bytes(raw)
        report['cases'][name] = dict(raw_sha256=hashlib.sha256(raw).hexdigest(),fps=fps,points=[])
    for codec,q in schedule(plan):
        for name,doc in report['cases'].items():
            ref = out/name/'ref.yuv'
            if sha(ref) != doc['raw_sha256']:
                raise ValueError('reference changed')
            print('Encoding', name, codec, q, flush=True)
            meta = dict(width=W,height=H,frames=N,fps=doc['fps'])
            row = measure(codec,q,meta,ref,bins,start+MAX_SECONDS)
            doc['points'].append(row)
            put(ref.parent/f'{codec}-{q}.json',row)
            print(row['status'],row.get('bytes'),row['elapsed_s'], flush=True)
    if {k:sha(p) for k,p in bins.items()} != identities:
        raise ValueError('executable changed during test')
    for doc in report['cases'].values():
        doc['comparisons'] = comparisons(doc['points'])
    report['elapsed_s'] = round(time.monotonic()-start,6)
    validate(plan,report)
    put(out/'heldout-av2-results.json',report)


if __name__ == '__main__':
    main()
