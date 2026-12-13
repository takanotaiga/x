#!/usr/bin/env python3
"""Run the frozen heldout-near-plan.json one operating point at a time."""
import argparse
import hashlib
import json
import math
import re
import sys
from pathlib import Path
import shutil
import subprocess
import tempfile
import time

from external import commands as external_commands
from extra import options as extra_options
from heldout_near_inputs import W, H, N, FRAME, cases
from near_audit import read_header
from pairwise_near import compare_metric
from rd import FF, MAP, OUTPUT, encode_command, put, quality, raw_input, run, sha

PLAN_SHA = 'a5ba3d66f954cbf091032dbdd7d29462966fc9f09001c8c5f6f19f9539a843cf'
MODEL = 'vmaf_v0.6.1'
METRICS = ('psnr', 'ssim', 'vmaf')
CODECS = ('x', 'x264', 'hevc', 'aom', 'vvc')


def load_plan():
    plan = Path(__file__).with_name('heldout-near-plan.json')
    if sha(plan) != PLAN_SHA:
        raise ValueError("protocol changed")
    doc = json.loads(plan.read_text())
    if sha(plan.with_name('heldout_near_inputs.py')) != doc['input_code_sha256']:
        raise ValueError("input code changed")
    return doc


def commands(codec, q, meta):
    # All paths in the evidence are symbolic. Use the repository's shared
    # baseline settings and keep full elementary-stream sizes.
    if codec == 'vvc':
        return external_commands(codec, meta, q, 'medium', None, 1, 'reference')
    if codec == 'x264':
        enc = (FF + raw_input(meta, 'INPUT') + MAP + OUTPUT + extra_options(codec, q)
               + ['-map_metadata', '-1', '-f', 'h264', '-n', 'STREAM'])
    else:
        enc = encode_command(codec, q, meta, 'INPUT', 'STREAM', 'slow', 'X',
                             near=True, single_thread=True, mix=True)
    if codec == 'x':
        return enc, ['X', 'decode', 'STREAM', 'OUTPUT']
    fmt = {'hevc': 'hevc', 'x264': 'h264', 'aom': 'obu'}[codec]
    return enc, FF + ['-f', fmt, '-i', 'STREAM'] + MAP + OUTPUT + [
        '-threads', '1', '-f', 'rawvideo', '-n', 'OUTPUT']


def audit(reference, decoded, bound=None):
    if len(reference) != len(decoded) or len(reference) != FRAME*N:
        raise ValueError("wrong frame geometry/count")
    frames = []
    for i in range(N):
        a, b = i*FRAME, (i+1)*FRAME
        hist = [0]*256
        for x, y in zip(reference[a:b], decoded[a:b]):
            hist[abs(x-y)] += 1
        peak = max(k for k, n in enumerate(hist) if n)
        if bound is not None and peak > bound:
            raise ValueError(f"frame {i} exceeds bound {bound}: {peak}")
        frames.append([sum(n*k*k for k, n in enumerate(hist)), peak])
    return {'sse': sum(x[0] for x in frames), 'peak': max(x[1] for x in frames),
            'frame_sse_peak': frames}


def execute(command, paths):
    args = [str(paths.get(k, k)) for k in command]
    start = time.monotonic()
    subprocess.run(args, check=True, stdout=subprocess.DEVNULL)
    return round(time.monotonic()-start, 6)


def verify_geometry(codec, path, q):
    if codec == 'x':
        if read_header(path) != (8, W, H, N, q):
            raise ValueError("bad GAL8 header or wrong bound")
        return
    fmt = {'x264': 'h264', 'hevc': 'hevc', 'aom': 'obu', 'vvc': 'vvc'}[codec]
    info = run(['ffprobe', '-v', 'error', '-f', fmt, '-i', path, '-select_streams', 'v:0',
                '-show_entries', 'stream=codec_name,width,height,pix_fmt', '-of', 'json'])
    stream, = json.loads(info)['streams']
    name = 'av1' if codec == 'aom' else fmt
    if stream != {'codec_name': name, 'width': W, 'height': H, 'pix_fmt': 'yuv420p'}:
        raise ValueError(f"unexpected coded stream: {stream}")


def point(codec, q, meta, raw, bits, bins):
    enc, dec = commands(codec, q, meta)
    with tempfile.TemporaryDirectory(dir=raw.parent) as d:
        stream, decoded = Path(d)/'coded', Path(d)/'out.yuv'
        paths = {**bins, 'INPUT': raw, 'STREAM': stream, 'OUTPUT': decoded}
        enc_s = execute(enc, paths)
        verify_geometry(codec, stream, q)
        dec_s = execute(dec, paths)
        data = audit(raw.read_bytes(), decoded.read_bytes(), q if codec == 'x' else None)
        if data['sse']:
            scores = quality(meta, raw, decoded, bins['vmaf'], MODEL, single_thread=True)
            calculated = 10*math.log10(255**2 * FRAME*N / data['sse'])
            if abs(scores['psnr']-calculated) > 1e-6:
                raise ValueError("integer SSE and metric PSNR disagree")
        else:
            scores = {'lossless': True}
        record = {'encoder': codec, 'q': q, 'bytes': stream.stat().st_size,
                  'encode_s': enc_s, 'decode_s': dec_s, 'encoded_sha256': sha(stream),
                  'decoded_sha256': sha(decoded), **data, **scores}
        if not record['bytes']:
            raise ValueError("empty stream")
        stream.replace(bits)
    return record


def compare(points, *, core=False):
    # Exact outcomes remain in the audit but never masquerade as finite PSNR.
    by_codec = {c: [p for p in points if p['encoder'] == c and p['sse']] for c in CODECS}
    result = {}
    for name, largest in [('primary', 2), ('sensitivity', 4)]:
        candidate = [p for p in by_codec['x'] if p['q'] <= largest]
        result[name] = {}
        for c in CODECS[1:4] if core else CODECS[1:]:
            control = by_codec[c]
            if not candidate or not control:
                result[name][c] = {'status': 'no finite comparison'}
                continue
            result[name][c] = {m: compare_metric(candidate, control, m) for m in METRICS}
    return result


def check_hash(value):
    if not isinstance(value, str) or not re.fullmatch('[0-9a-f]{64}', value):
        raise ValueError("expected SHA-256 digest")


def validate(plan, doc, *, core=False):
    if doc['plan_sha256'] != PLAN_SHA or set(doc['cases']) != set(plan['case_i420_sha256']):
        raise ValueError("different protocol or missing cases")
    if (doc['model'] != MODEL or set(doc['binary_sha256']) !=
            {'ffmpeg', 'ffprobe', 'X', 'vmaf', 'vvencapp', 'vvdecapp'}):
        raise ValueError("missing tool identity or different model")
    for value in doc['binary_sha256'].values():
        check_hash(value)
    if core and doc.get('scope') != 'GAL8, AVC, HEVC, AV1':
        raise ValueError("primary scope missing")
    codecs = CODECS[:4] if core else CODECS
    expected = [(c, q) for c in codecs for q in plan['ladder'][c]]
    for name, case in doc['cases'].items():
        digest = plan['case_i420_sha256'][name]
        source = name if name in plan['sources'] else name.rsplit('-', 1)[0]
        if case['raw_sha256'] != digest or case['fps'] != plan['sources'][source]['fps']:
            raise ValueError("unverified source")
        if [(p['encoder'], p['q']) for p in case['points']] != expected:
            raise ValueError("missing/duplicate operating points")
        for p in case['points']:
            for key in ('encoded_sha256', 'decoded_sha256'):
                check_hash(p[key])
            frames = p['frame_sse_peak']
            if (len(frames) != N or type(p['bytes']) is not int or p['bytes'] <= 0
                    or any(type(k) is not int or type(s) is not int for s, k in frames)
                    or p['sse'] != sum(k for k, _ in frames)
                    or p['peak'] != max(k for _, k in frames)
                    or any(not 0 <= k <= 255 or not k*k <= s <= FRAME*k*k for s, k in frames)):
                raise ValueError("invalid frame audit")
            if p['encoder'] == 'x' and p['peak'] > p['q']:
                raise ValueError("bound violation")
            if ((p['sse'] == 0) != (p['decoded_sha256'] == digest)
                    or (p['sse'] == 0) != p.get('lossless', False)):
                raise ValueError("inconsistent decoded digest")
            if p['sse']:
                psnr = 10*math.log10(255**2 * FRAME*N / p['sse'])
                if (not all(math.isfinite(p[m]) for m in METRICS)
                        or abs(p['psnr']-psnr) > 1e-6):
                    raise ValueError("invalid quality")
        if case['comparisons'] != compare(case['points'], core=core):
            raise ValueError("reported deltas do not reproduce")


def split_reports(plan, report, complete):
    """Stage the fixed four-codec core and explicitly separate secondary VVC rows."""
    main = {**report, 'scope': 'GAL8, AVC, HEVC, AV1', 'cases': {}}
    secondary = {'plan_sha256': PLAN_SHA, 'scope': 'VVC supplement', 'cases': {}}
    if complete:
        validate(plan, report)
    for name, case in report['cases'].items():
        common = {k: case[k] for k in ('raw_sha256','fps')}
        points = [p for p in case['points'] if p['encoder'] != 'vvc']
        main['cases'][name] = {**common, 'points': points, 'comparisons': compare(points, core=True)}
        if complete:
            secondary['cases'][name] = {
                **common, 'points': [p for p in case['points'] if p['encoder'] == 'vvc'],
                'comparisons': {key: vals['vvc'] for key, vals in case['comparisons'].items()}}
    validate(plan, main, core=True)
    return main, secondary if complete else None


def verify_reports(plan, main_path, secondary_path=None):
    main = json.loads(main_path.read_text())
    validate(plan, main, core=True)
    if secondary_path is None:
        return
    secondary = json.loads(secondary_path.read_text())
    if (secondary['primary_file_sha256'] != sha(main_path)
            or secondary['plan_sha256'] != PLAN_SHA or secondary['scope'] != 'VVC supplement'
            or set(secondary['cases']) != set(main['cases'])):
        raise ValueError("VVC supplement belongs to a different report")
    for name, case in main['cases'].items():
        other = secondary['cases'][name]
        if (any(case[k] != other[k] for k in ('raw_sha256', 'fps'))
                or set(other['comparisons']) != set(case['comparisons'])):
            raise ValueError("different supplementary source or comparison")
        case['points'] += other['points']
        for key, vals in case['comparisons'].items():
            vals['vvc'] = other['comparisons'][key]
    validate(plan, main)


def wait_for_memory(min_free_mib):
    while True:
        lines = Path('/proc/meminfo').read_text().splitlines()
        available = next(int(line.split()[1]) for line in lines if line.startswith('MemAvailable:'))
        if available >= min_free_mib * 1024:
            return
        time.sleep(10)


def main():
    if sys.argv[1:2] == ['--verify']:
        parser = argparse.ArgumentParser(description='Validate a frozen report, without decoding.')
        parser.add_argument('--verify', type=Path, required=True)
        parser.add_argument('supplement', nargs='?', type=Path)
        args = parser.parse_args()
        verify_reports(load_plan(), args.verify, args.supplement)
        print('Manifest, point coverage, frame audits, PSNR and interpolations verified.')
        return
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('inputs', type=Path)
    parser.add_argument('out', type=Path)
    parser.add_argument('--xcodec', type=Path, required=True)
    parser.add_argument('--vmaf-bin', type=Path, required=True)
    parser.add_argument('--vvc-bin-dir', type=Path, required=True)
    parser.add_argument('--only', nargs='+', choices=CODECS, default=CODECS)
    parser.add_argument('--min-free-mib', type=int, default=0,
                        help='Linux: wait until this much memory is available before each encode')
    a = parser.parse_args()
    plan = load_plan()
    bins = {'ffmpeg': Path(shutil.which('ffmpeg')), 'ffprobe': Path(shutil.which('ffprobe')),
            'X': a.xcodec.resolve(), 'vmaf': a.vmaf_bin.resolve(),
            **{b: (a.vvc_bin_dir/b).resolve() for b in ('vvencapp','vvdecapp')}}
    identity = {k: sha(path) for k, path in bins.items()}
    out = a.out.resolve()
    out.mkdir(exist_ok=True, parents=True)
    report = {'plan_sha256': PLAN_SHA, 'binary_sha256': identity,
              'ffmpeg': run(['ffmpeg', '-version']).splitlines()[0],
              'model': MODEL, 'cases': {}}
    complete = core_complete = True
    for name, fps, raw in cases(a.inputs, plan['sources']):
        digest = hashlib.sha256(raw).hexdigest()
        if digest != plan['case_i420_sha256'][name]:
            raise ValueError("changed input")
        meta = dict(width=W, height=H, frames=N, fps=fps)
        folder = out/name
        folder.mkdir(exist_ok=True)
        src = folder/'ref.yuv'
        if not src.exists():
            src.write_bytes(raw)
        if sha(src) != digest:
            raise ValueError("wrong input in existing work area")
        case = report['cases'][name] = {'raw_sha256': digest, 'fps': fps, 'points': []}
        for c in CODECS:
            for q in plan['ladder'][c]:
                key = f'{c}-{q}'
                path, bits = folder/(key+'.json'), folder/(key+'.bin')
                cfg = {'plan': PLAN_SHA, 'source': digest, 'binaries': identity,
                       'commands': [list(cmd) for cmd in commands(c,q,meta)]}
                if path.exists():
                    cached = json.loads(path.read_text())
                    record = cached['point']
                    if (cached['config'] != cfg or record['encoded_sha256'] != sha(bits)
                            or (record['encoder'], record['q']) != (c,q)):
                        raise ValueError("stale cached point")
                elif c not in a.only:
                    complete = False
                    if c != 'vvc':
                        core_complete = False
                    continue
                else:
                    if bits.exists():
                        raise FileExistsError("untracked stream")
                    if a.min_free_mib:
                        wait_for_memory(a.min_free_mib)
                    print('Encoding', name, key, flush=True)
                    record = point(c, q, meta, src, bits, bins)
                    put(path, {'config': cfg, 'point': record})
                case['points'].append(record)
        case['comparisons'] = compare(case['points'])
    if core_complete:
        if identity != {k: sha(path) for k, path in bins.items()}:
            raise ValueError("executables changed")
        core, supplement = split_reports(plan, report, complete)
        core_path = out/'heldout-near-results.json'
        put(core_path, core)
        print('All 60 core points verified.')
        if supplement is not None:
            supplement['primary_file_sha256'] = sha(core_path)
            other_path = out/'heldout-near-vvc.json'
            put(other_path, supplement)
            verify_reports(plan, core_path, other_path)
            print('All 15 supplemental VVC points verified against the primary report.')


if __name__ == '__main__':
    main()
