"""Audit the published records, optionally including the private files.

These checks do not start an encoder or decoder and do not access the network.
"""
from argparse import ArgumentParser
from pathlib import Path
import contextlib
import io
import json
import math
import re
import struct

import transfer as t

PLAN = '825e26afec3cfc5ec6640c3f807e4a49fe13e7a612e23acfe564ddfdfc9052fb'
RECORDS = {
    'primary': '2bb5f6e33b873528be4600c333821aa7a4240632ae69687b51562909bdd4f9da',
    'preserve': 'eb8fa345e637a2ebb5af05a2f243248a3706481c3817e438dbd75d6220cf9ab2',
    'secondary': '666a48195085fe912bfd05f1828b9bc67e71fc284e25e47b426cccf51092205f',
}


def test_samples(root, name):
    bits = t.FORMATS[name]
    raw = (root/(name+'.raw')).read_bytes()
    norm = (root/(name+'.i420')).read_bytes()
    assert t.sha(raw) == t.RAW_HASH[name]
    assert t.sha(norm) == t.NORMAL_HASH[name]
    assert t.describe(norm) == t.load(root/'plan.json')['normalized'][name]
    size = bits // 8
    count = 0
    for frame in (0, 1):
        for plane in range(3):
            step = 1 if plane == 0 else 2
            h, w = 2160//step, 3840//step
            raw_at = (3*frame + plane)*t.SAMPLES
            norm_at = frame*t.SIZE + [0, t.SAMPLES, t.SAMPLES*5//4][plane]
            # Four edges and a regular sample through the interior.
            for y in sorted(set(range(0,h,83)) | {1,h-2,h-1}):
                for x in sorted(set(range(0,w,113)) | {1,w-2,w-1}):
                    vals = []
                    for j in range(step):
                        for i in range(step):
                            at = size*(raw_at + (y*step+j)*3840 + x*step + i)
                            vals.append(int.from_bytes(raw[at:at+size], 'little'))
                    den = (1 << (bits-8))*len(vals)
                    expected = min(255, math.floor(sum(vals)/den + .5))
                    assert norm[norm_at + y*w + x] == expected
                    count += 1
    return count


def check(root, artifacts, primary_only):
    assert t.sha((root/'plan.json').read_bytes()) == PLAN
    plan = t.load(root/'plan.json')
    for f, h in plan['scripts'].items():
        assert t.sha((t.BASE/f).read_bytes()) == h
    for name in t.FORMATS:
        assert plan['normalized'][name]['sha256'] == t.NORMAL_HASH[name]
        assert plan['raw'][name]['sha256'] == t.RAW_HASH[name]
        if artifacts:
            print(name, test_samples(root, name), 'independent conversion samples')
    ratios = [r[i+1]/r[i] for r in plan['winter_variation'] for i in (2,4)]
    assert len(ratios) == 12 and min(ratios) > 4
    print(f'Winter Drive BE/LE variation range: {min(ratios):.2f} to {max(ratios):.2f}')
    for method in t.OPTIONS:
        assert plan['commands'][method] == t.commands(method)
    actions = ('primary',) if primary_only else ('primary', 'preserve', 'secondary')
    for action in actions:
        assert t.sha((root/(action+'.json')).read_bytes()) == RECORDS[action]
    for action in actions:
        print(action)
        t.verify(root, action, artifacts)
        for row in t.load(root/(action+'.json')):
            assert row['accepted']
            assert re.fullmatch('[0-9a-f]{64}',row['stream_sha256'])
            assert row['guard']['cpu'] == 4 and 90 <= row['guard']['idle_pct'] <= 100
            if action == 'preserve':
                assert row['input_sha256'] != row['decoded']['sha256']
                assert 'bytes' not in row and row['method'] == 'history'
            if artifacts:
                name, method = row['source'], row['method']
                stem = name + ('-avc' if action == 'secondary' else '')
                case = root/(stem+'-'+method)
                if action == 'preserve':
                    assert (root/(name+'-avc.i420')).read_bytes() == (case/'decoded.i420').read_bytes()
                else:
                    assert (root/(stem+'.i420')).read_bytes() == (case/'decoded.i420').read_bytes()
                assert not (case/'source.i420').exists()
                if method != 'gal7':
                    info = json.loads((case/'probe.stdout').read_bytes())
                    stream, = info['streams']
                    codec = dict(hevc='hevc', aom='av1', ffv1='ffv1', history='h264')
                    assert stream['codec_name'] == codec[method]
                    assert (stream['width'], stream['height']) == (3840, 2160)
                    assert stream['pix_fmt'] == 'yuv420p'
                if method == 'ffv1':
                    assert [int(p['size']) for p in info['packets']] == row['packet_bytes']
                    assert int(info['streams'][0]['extradata_size']) == row['header_bytes']
                if method == 'gal7':
                    with (case/'stream').open('rb') as f:
                        header = struct.unpack('<3sBHHI', f.read(12))
                    assert header == (b'GAL', 7, 3840, 2160, 2)
    print('accepted recorded exactness and accounting gates')


if __name__ == '__main__':
    p = ArgumentParser()
    p.add_argument('root', type=Path, nargs='?', default=t.BASE)
    p.add_argument('--artifacts', action='store_true')
    p.add_argument('--primary-only', action='store_true')
    args = p.parse_args()
    if not __debug__:
        raise RuntimeError('asserts required')
    # Do not emit partial ratios after a malformed, failed or incomplete run.
    output = io.StringIO()
    with contextlib.redirect_stdout(output):
        check(args.root, args.artifacts, args.primary_only)
    print(output.getvalue(), end='')
