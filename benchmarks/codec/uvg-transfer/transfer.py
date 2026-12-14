"""Process-isolated exact comparison on two bounded UVG-VCM prefixes."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import resource
import shutil
import subprocess
import time

from get_prefix import FORMATS, SAMPLES

BASE = Path(__file__).resolve().parent
SIZE = SAMPLES * 3 // 2
FF = ['ffmpeg', '-nostdin', '-hide_banner', '-v', 'error', '-xerror',
      '-threads', '1', '-filter_threads', '1']
RAW = ['-f', 'rawvideo', '-pixel_format', 'yuv420p', '-video_size', '3840x2160',
       '-framerate', '60', '-i', 'source.i420']
OUTPUT = ['-map', '0:v:0', '-an', '-sn', '-dn', '-map_metadata', '-1',
          '-fps_mode', 'passthrough', '-noautoscale', '-pix_fmt', '+yuv420p']
OPTIONS = {
    'gal7': ['xcodec', 'encode-mix', 'source.i420', 'stream', '3840', '2160', '2', '0'],
    'hevc': ['-c:v', 'libx265', '-preset', 'slow', '-x265-params',
             'lossless=1:pools=none:frame-threads=1:log-level=error:info=0'],
    'aom': ['-c:v', 'libaom-av1', '-threads', '1', '-cpu-used', '3', '-b:v', '0',
            '-row-mt', '1', '-lag-in-frames', '35', '-crf', '0'],
    'ffv1': ['-c:v', 'ffv1', '-threads', '1', '-level', '3', '-coder', '2',
             '-context', '1', '-g', '120', '-slices', '4', '-slicecrc', '1'],
    'history': ['-c:v', 'libx264', '-threads', '1', '-preset', 'medium', '-crf', '23',
                '-x264-params', 'bframes=0:threads=1', '-bsf:v', 'filter_units=remove_types=6'],
}
DECODERS = {'hevc': ('hevc', 'hevc'), 'aom': ('obu', 'libdav1d'),
            'ffv1': ('matroska', 'ffv1'), 'history': ('h264', 'h264')}
METHODS = ['gal7', 'hevc', 'aom', 'ffv1']
DUR = 180
LIMIT = 4 << 30
RAW_HASH = {'WinterDrive': '90f1218cbf6684af9cb1b09c3fe1db2f92e58192197cd381b640971920001aa1',
            'SyntheticCity': '14fc6f5235020b9442406d0952c61ccb73280147e7af84bf3e11755ecde07ca0'}
NORMAL_HASH = {'WinterDrive': '281015dfc8ccf6daa418bb2cb20c11064fb68fd72deedff55ee289c592302fd7',
               'SyntheticCity': '649a3bc6f6ed9834615a599a26a42f9f44bbc7ee52c2b14ce60820703273e590'}


def sha(b):
    return hashlib.sha256(b).hexdigest()


def describe(b):
    if len(b) != SIZE * 2:
        raise ValueError('expected exactly two 4K I420 frames')
    return {'sha256': sha(b), 'frame_sha256': [sha(b[:SIZE]), sha(b[SIZE:])], 'bytes': len(b)}


def load(path):
    return json.loads(path.read_text())


def save(path, data):
    with path.open('x') as f:
        json.dump(data, f, ensure_ascii=True, indent=2, allow_nan=False)
        f.write('\n')


def commands(method):
    if method == 'gal7':
        return {'encode': OPTIONS[method], 'decode': ['xcodec', 'decode', 'stream', 'decoded.i420']}
    fmt, dec = DECODERS[method]
    return {'encode': FF + RAW + OUTPUT + OPTIONS[method] + ['-f', fmt, '-n', 'stream'],
            'decode': FF + ['-c:v', dec, '-f', fmt, '-i', 'stream'] + OUTPUT +
                      ['-threads', '1', '-c:v', 'rawvideo', '-f', 'rawvideo', '-n', 'decoded.i420'],
            'probe': ['ffprobe', '-v', 'error', '-threads', '1', '-f', fmt, '-i', 'stream',
                      '-show_entries', 'stream=codec_name,width,height,pix_fmt,extradata_size:packet=size',
                      '-of', 'json']}


def versions(work):
    deps = subprocess.check_output(['ldd', shutil.which('ffmpeg')], text=True).splitlines()
    pins = {name: sha(Path(shutil.which(name)).read_bytes()) for name in ('ffmpeg', 'ffprobe')}
    for row in deps:
        if row.strip().startswith(('libx265.', 'libx264.', 'libavcodec.', 'libavformat.',
                                   'libaom.', 'libdav1d.', 'libavutil.')):
            name, _, path, *_ = row.split()
            pins[name] = sha(Path(path).read_bytes())
    for file in ('normalize', 'xcodec'):
        pins[file] = sha((work/file).read_bytes())
    pins['ffmpeg_version'] = subprocess.check_output(['ffmpeg', '-version'], text=True).splitlines()[0]
    return pins


def freeze(work):
    endian = [list(map(int, line.split())) for line in (work/'endian.txt').read_text().splitlines()]
    assert [(r[0], r[1]) for r in endian] == [(t, p) for t in range(2) for p in range(3)]
    assert all(0 < 4*r[i] < r[i+1] for i in (2, 4) for r in endian)
    doc = {'source_revision': '1e60e358b3cddbad293d7208ba5c548ea2e33846',
           'raw': {}, 'normalized': {}, 'winter_variation': endian,
           'commands': {m: commands(m) for m in OPTIONS}, 'binaries': versions(work),
           'scripts': {s: sha((BASE/s).read_bytes()) for s in
                       ('get_prefix.py', 'transfer.py', 'normalize.cpp')},
           'sequence': list(FORMATS), 'order': METHODS,
           'guard': {'max_child_s': DUR, 'address_space_bytes': LIMIT,
                     'min_idle_pct': 90, 'min_available_bytes': 6 << 30,
                     'min_remaining_s_for_avc_pair': 400}}
    for name, bits in FORMATS.items():
        meta = load(work/(name+'-info.json'))
        b = (work/(name+'.raw')).read_bytes()
        assert len(b) == meta['byte_count'] == 2*SAMPLES*3*(bits//8)
        assert meta['total'] == len(b)*300 and sha(b) == meta['sha256'] == RAW_HASH[name]
        doc['raw'][name] = meta
        doc['normalized'][name] = describe((work/(name+'.i420')).read_bytes())
        assert doc['normalized'][name]['sha256'] == NORMAL_HASH[name]
    save(work/'plan.json', doc)


def guard():
    cpu, = os.sched_getaffinity(0)
    def sample():
        row = next(l for l in Path('/proc/stat').read_text().splitlines() if l.startswith(f'cpu{cpu} '))
        t = list(map(int, row.split()[1:9]))
        return t[3], sum(t)
    i, a = sample()
    time.sleep(2)
    j, b = sample()
    ratio = (j-i)/max(1, b-a)
    avail = int(next(l for l in Path('/proc/meminfo').read_text().splitlines()
                     if l.startswith('MemAvailable:')).split()[1])*1024
    if ratio < .90 or avail <= 6 << 30:
        raise RuntimeError('guard failed')
    return {'cpu': cpu, 'idle_pct': round(100*ratio, 3), 'available_bytes': avail}


def invoke(work, path, args, end, phase):
    args = args[:]
    if args[0] == 'xcodec':
        args[0] = str(work/'xcodec')
    timeout = min(DUR, end-time.monotonic())
    if timeout <= 0:
        raise RuntimeError('wall cap')
    t = time.monotonic()
    try:
        p = subprocess.run(args, cwd=path, stdin=subprocess.DEVNULL, capture_output=True,
                           timeout=timeout)
        code, out, err = p.returncode, p.stdout, p.stderr
    except subprocess.TimeoutExpired as e:
        code, out, err = 'timeout', e.stdout or b'', e.stderr or b''
    elapsed = time.monotonic()-t
    (path/(phase+'.stdout')).write_bytes(out)
    (path/(phase+'.stderr')).write_bytes(err)
    return {'exit': code, 'seconds': round(elapsed, 4), 'error_log': bool(err.strip())}


def one(work, source, method, end):
    path = work/(source.stem+'-'+method)
    path.mkdir(mode=0o700)
    # Only the encoder sees this link. Remove it before all standalone decodes.
    original = source.read_bytes()
    link = path/'source.i420'
    os.link(source, link)
    entry = {'method': method, 'accepted': False, 'guard': guard()}
    for k, args in commands(method).items():
        entry[k] = invoke(work, path, args, end, k)
        if k == 'encode':
            link.unlink()
        if entry[k]['exit'] != 0 or entry[k]['error_log']:
            entry['failure'] = k
            return entry
    stream = (path/'stream').read_bytes()
    decoded = (path/'decoded.i420').read_bytes()
    if source.read_bytes() != original or not stream:
        raise RuntimeError('source mutation or empty stream')
    if len(decoded) != 2*SIZE or (method != 'history' and decoded != original):
        entry['failure'] = 'output'
        return entry
    if method != 'gal7':
        probe = load(path/'probe.stdout')
        st, = probe['streams']
        expected = {'aom': 'av1', 'hevc': 'hevc', 'history': 'h264', 'ffv1': 'ffv1'}[method]
        if (st['codec_name'], st['width'], st['height'], st['pix_fmt']) != (
                expected, 3840, 2160, 'yuv420p'):
            entry['failure'] = 'layout'
            return entry
    entry['decoded'] = describe(decoded)
    entry['stream_sha256'] = sha(stream)
    if method != 'history':
        if method == 'ffv1':
            packets = [int(p['size']) for p in probe['packets']]
            header = int(st['extradata_size'])
            if len(packets) != 2 or header <= 0 or sum(packets)+header > len(stream):
                raise RuntimeError('FFV1 accounting')
            entry.update(packet_bytes=packets, header_bytes=header, container_bytes=len(stream),
                         bytes=sum(packets)+header)
        else:
            entry['bytes'] = len(stream)
    entry['accepted'] = True
    return entry


def phase(work, action, end):
    plan = load(work/'plan.json')
    assert versions(work) == plan['binaries']
    for m in OPTIONS:
        assert commands(m) == plan['commands'][m]
    for s, h in plan['scripts'].items():
        assert sha((BASE/s).read_bytes()) == h
    (work/(action+'.started')).touch(exist_ok=False)
    rows = []
    if action == 'preserve':
        assert end-time.monotonic() >= 400
        verify(work, 'primary', True)
        assert all(row['accepted'] for row in load(work/'primary.json'))
    if action == 'secondary':
        verify(work, 'preserve', True)
        assert all(row['accepted'] for row in load(work/'preserve.json'))
    for i, name in enumerate(FORMATS):
        source = work/(name+'.i420')
        if action == 'secondary':
            source = work/(name+'-avc.i420')
            expected = load(work/'preserve.json')[i]['decoded']
        else:
            expected = plan['normalized'][name]
        if describe(source.read_bytes()) != expected:
            raise RuntimeError('input changed')
        for method in (['history'] if action == 'preserve' else METHODS):
            row = one(work, source, method, end)
            row.update(source=name, input_sha256=expected['sha256'])
            rows.append(row)
            if method == 'history' and row['accepted']:
                os.link(work/(name+'-history')/'decoded.i420', work/(name+'-avc.i420'))
            save(work/(source.stem+'-'+method+'.json'), row)
            print(name, method, row['accepted'], row.get('bytes'), row.get('failure'), flush=True)
    save(work/(action+'.json'), rows)
    verify(work, action, True)


def verify(work, action, artifacts=False):
    plan = load(work/'plan.json')
    rows = load(work/(action+'.json'))
    order = ['history'] if action == 'preserve' else METHODS
    assert [(r['source'],r['method']) for r in rows] == [(s,m) for s in FORMATS for m in order]
    for r in rows:
        n, m = r['source'], r['method']
        expected = plan['normalized'][n]
        if action == 'secondary':
            history = next(z for z in load(work/'preserve.json') if z['source'] == n)
            assert history['accepted']
            expected = history['decoded']
        assert expected['bytes'] == SIZE*2 and r['input_sha256'] == expected['sha256']
        if not r['accepted']:
            assert 'bytes' not in r and 'failure' in r
            continue
        for k in commands(m):
            assert r[k]['exit'] == 0 and not r[k]['error_log'] and 0 < r[k]['seconds'] <= DUR+1
        assert r['guard']['idle_pct'] >= 90 and r['guard']['available_bytes'] > 6 << 30
        assert r['decoded']['bytes'] == SIZE*2 and len(r['decoded']['frame_sha256']) == 2
        if m != 'history':
            assert expected == r['decoded'] and r['bytes'] > 0
        if m == 'ffv1':
            assert len(r['packet_bytes']) == 2 and 0 < r['header_bytes']
            assert r['bytes'] == sum(r['packet_bytes'])+r['header_bytes'] <= r['container_bytes']
        if artifacts:
            stem = n+('-avc' if action == 'secondary' else '')
            path = work/(stem+'-'+m)
            assert describe((path/'decoded.i420').read_bytes()) == r['decoded']
            assert sha((path/'stream').read_bytes()) == r['stream_sha256']
            if m != 'history':
                assert (path/'stream').stat().st_size == r.get('container_bytes', r['bytes'])
    if action != 'preserve':
        for n in FORMATS:
            grid = {v['method']: v['bytes'] for v in rows if v['source'] == n and v['accepted']}
            if 'gal7' in grid:
                print(n, {k:round(100*(grid['gal7']/size-1),2) for k,size in grid.items() if k!='gal7'})


def main():
    p = argparse.ArgumentParser()
    p.add_argument('action', choices=['freeze','primary','preserve','secondary','verify','audit'])
    p.add_argument('dir', type=Path)
    p.add_argument('--seconds', type=int, default=600, choices=range(1,1201), metavar='LIMIT')
    args = p.parse_args()
    if not __debug__:
        raise RuntimeError('asserts required')
    resource.setrlimit(resource.RLIMIT_AS, (LIMIT, LIMIT))
    resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
    work = args.dir.resolve()
    if args.action == 'freeze':
        freeze(work)
    elif args.action in ('verify','audit'):
        plan = load(work/'plan.json')
        for name in FORMATS:
            assert NORMAL_HASH[name] == plan['normalized'][name]['sha256']
            assert RAW_HASH[name] == plan['raw'][name]['sha256']
        for name in ('primary','preserve','secondary'):
            if name != 'primary' and not (work/(name+'.json')).exists():
                break
            verify(work, name, args.action == 'audit')
    else:
        phase(work, args.action, time.monotonic()+args.seconds)


if __name__ == '__main__':
    main()
