#!/usr/bin/env python3
"""Read-only GAL8 byte accounting and per-geometry comparison from frozen reports."""
import argparse
import hashlib
import json
from pathlib import Path
import struct
import zlib

from pairwise_near import compare_metric

ROOT = Path(__file__).resolve().parent


def parse(path):
    """Read only framing + arithmetic-coded anchor spans, not video samples."""
    data = path.read_bytes()
    if data[:4] != b'GAL\x08' or len(data) < 16:
        raise ValueError('not a GAL8 stream')
    if zlib.crc32(data[:12]) != int.from_bytes(data[12:16],'little'):
        raise ValueError('bad header CRC')
    w,h = struct.unpack_from('<HH',data,4)
    n = int.from_bytes(data[8:11],'little')
    # Sequence::interval is the first syntax on each anchor after frame
    # zero. Contexts 165,166,167 are reserved in GAL8, so their state can
    # be reconstructed without interpreting the intervening pictures.
    prob = [2048]*3
    anchors, sizes, pos, next_anchor = [0], [], 16, 1
    for i in range(n):
        length,crc = struct.unpack_from('<II',data,pos)
        body = memoryview(data)[pos+8:pos+8+length]
        if (length < 5 or len(body) != length or body[0] or zlib.crc32(body) != crc):
            raise ValueError('bad picture packet')
        sizes.append(length)
        pos += 8+length
        if i != next_anchor:
            continue
        # The first packet in a span is its right endpoint. The rest
        # are reconstructed interiors; the next endpoint follows them.
        value, width, cursor = int.from_bytes(body[1:5],'big'), 0xffffffff, 5

        def bit(context):
            nonlocal value,width,cursor
            p = prob[context]
            cut = (width >> 12)*p
            one = int(value >= cut)
            if one:
                value -= cut
                width -= cut
                prob[context] -= (p+15)>>5
            else:
                width = cut
                prob[context] += (4096-p+15)>>5
            while width < 1<<24:
                value = (value<<8) | body[cursor]
                width <<= 8
                cursor += 1
            return one

        high = bit(0)
        gap = 1+2*high+bit(1+high)
        anchors.append(anchors[-1]+gap)
        next_anchor += gap
    if pos != len(data) or next_anchor != n or anchors[-1] != n-1:
        raise ValueError('invalid span or trailing bytes')
    return hashlib.sha256(data).hexdigest(), dict(geometry=[w,h,n],bound=data[11],
        anchor_display_indices=anchors, payload_lengths_coding_order=sizes)


def ledger_stats(item, point, geometry):
    w,h,n = geometry
    sizes, anchors = item['payload_lengths_coding_order'],item['anchor_display_indices']
    if (item['geometry'] != geometry or item['bound'] != point['q']
            or not anchors or anchors[0] != 0 or anchors[-1] != n-1
            or any(not 1 <= b-a <= 4 for a,b in zip(anchors,anchors[1:]))
            or len(sizes) != n or min(sizes) < 5 or sum(sizes)+16+8*n != point['bytes']):
        raise ValueError('ledger inconsistent with stream metadata')
    errors = ([f['sse'] for f in point['frame_audit']] if 'frame_audit' in point
              else [f[0] for f in point['frame_sse_peak']])
    if len(errors) != n or any(errors[i] != 0 for i in anchors):
        raise ValueError('reported nonzero distortion at an exact anchor')
    # Frame 0, then the right endpoint directly after each previous
    # endpoint's completed subtree (coding position = left index + 1).
    indices = [0]+[a+1 for a in anchors[:-1]]
    anchor_bytes = sum(sizes[i] for i in indices)
    return dict(exact_anchors=len(anchors), total_frames=n, stream_bytes=point['bytes'],
                framing=16+8*n, range_initial_bytes=5*n, first_payload=sizes[0],
                anchor_payload=anchor_bytes, interior_payload=sum(sizes)-anchor_bytes)


def evidence(folder):
    def load(name):
        return json.loads((folder/(name+'.json')).read_text())

    cases, binaries = {}, set()
    for key, suffix, ref in [('Demo 4K full','4k-all','near-extra-4k-all'),
                             ('Demo 4K first 8','4k-first8','near-extra-4k-first8'),
                             ('Demo center','center-9','external-vvc-center-9')]:
        run, extra = load('near-gal8-'+suffix), load(ref)
        cfg = run['config']
        binaries.add(run['codec_sha256'])
        if cfg['source'] != extra['config']['source'] or cfg['x_version'] != 8:
            raise ValueError('demo geometry or profile mismatch')
        src = cfg['source']
        rows = run['points']+[p for p in extra['points'] if p['encoder'] != 'vp9']
        if suffix == '4k-first8':
            prefix = load('near-gal6-4k-first8')
            for field in ('source','profile','presets','single_thread'):
                if prefix['config'][field] != cfg[field]:
                    raise ValueError('different prefix settings for the AV1 control')
            rows += [p for p in prefix['points'] if p['encoder']=='aom']
        cases[key] = ([src[k] for k in ('width','height','frames')], rows)

    main, vvc = load('heldout-near-results'),load('heldout-near-vvc')
    if vvc['primary_file_sha256'] != hashlib.sha256((folder/'heldout-near-results.json').read_bytes()).hexdigest():
        raise ValueError('unlinked VVC supplement')
    for name,case in main['cases'].items():
        if name == 'seeded_stress':
            continue
        other = vvc['cases'][name]
        if case['raw_sha256'] != other['raw_sha256'] or case['fps'] != other['fps']:
            raise ValueError('unmatched VVC input')
        cases[name] = ([640,360,12],case['points']+other['points'])
    av2 = load('heldout-av2-results')
    binaries.update([main['binary_sha256']['X'],av2['binary_sha256']['X']])
    if len(binaries) != 1:
        raise ValueError('different GAL8 binary')
    for name,case in av2['cases'].items():
        if not all(p['status']=='ok' and p['sse']>0 for p in case['points']):
            raise ValueError('incomplete AV2 points')
        cases[name+' AV2'] = ([128,96,5],case['points'])
    return cases


def summarize(cases, ledger):
    result = {}
    for name,(geo,rows) in cases.items():
        gal = sorted([p for p in rows if p['encoder']=='x' and p['q']<=2],key=lambda p:p['q'])
        if [p['q'] for p in gal] != [1,2]:
            raise ValueError('missing B1/B2')
        byte_counts = [ledger_stats(ledger[p['encoded_sha256']],p,geo) for p in gal]
        if (ledger[gal[0]['encoded_sha256']]['anchor_display_indices']
                != ledger[gal[1]['encoded_sha256']]['anchor_display_indices']):
            raise ValueError('different B1/B2 anchor schedules')
        refs = {}
        for c in sorted({p['encoder'] for p in rows}-{'x'}):
            controls = [p for p in rows if p['encoder']==c]
            ranges = {m:compare_metric(gal,controls,m) for m in ('psnr','ssim')}
            if len(controls)==1:
                r = controls[0]
                ranges['single_point_B1'] = {'q': r['q'],'delta_pct':100*(gal[0]['bytes']/r['bytes']-1),
                    'psnr_difference':gal[0]['psnr']-r['psnr'],'ssim_difference':gal[0]['ssim']-r['ssim']}
            if all('peak' in p for p in controls):
                ranges['observed_peak_at_most_B'] = {
                    str(b):[(p['q'],p['bytes']) for p in controls if p['peak']<=b] for b in (1,2)}
            ranges['above_both_scores_below_anchor_payload'] = [
                dict(B=g['q'],q=p['q'],bytes=p['bytes'],peak=p.get('peak'),
                     psnr_pair=[g['psnr'],p['psnr']],ssim_pair=[g['ssim'],p['ssim']])
                for g,stats in zip(gal,byte_counts) for p in controls
                if p['bytes'] < stats['anchor_payload'] and p['psnr'] > g['psnr'] and p['ssim'] > g['ssim']]
            refs[c] = ranges
        result[name] = {'geometry':geo,'B1_B2':byte_counts,'controls':refs}
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--evidence',type=Path,default=ROOT/'evidence')
    parser.add_argument('--streams',nargs='+',type=Path,
                        help='rebuild the payload ledger using the corresponding original GAL8 files')
    args = parser.parse_args()
    cases = evidence(args.evidence)
    required = {p['encoded_sha256'] for _,rows in cases.values() for p in rows
                if p['encoder']=='x' and p['q'] in (1,2)}
    if args.streams:
        ledger = dict(parse(path) for path in args.streams)
    else:
        ledger = json.loads((args.evidence/'near-frame-ledger.json').read_text())
    if set(ledger) != required:
        raise ValueError('wrong set of stream digests')
    report = summarize(cases, ledger)
    print(json.dumps(ledger if args.streams else report,indent=2,allow_nan=False))


if __name__ == '__main__':
    main()
