"""Generate both synthetic inputs and verify every complete T1 alternative before scoring."""
import argparse
import hashlib
import json
import struct
import subprocess
import tempfile
import zlib
from pathlib import Path

HERE = Path(__file__).resolve().parent
FRAME = 320*192*3//2
FROZEN = '5f97703d01863179b31335cd4824c65c41432a25c886998bd8f5cde3ab8243b8'
PLAN = json.loads((HERE/'protocol.json').read_text())


def need(ok, reason):
    if not ok:
        raise ValueError(reason)


def digest(data):
    return hashlib.sha256(data).hexdigest()


def sha(path):
    return digest(path.read_bytes())


def packets(data, start):
    parts = []
    while start < len(data):
        n, crc = struct.unpack_from('<II', data, start)
        packet = data[start:start+8+n]
        need(n >= 5 and len(packet) == n+8 and zlib.crc32(packet[8:]) == crc, "packet framing")
        parts.append(packet)
        start += n+8
    return parts


def audit_stream(data, q, mask, anchor):
    prefix = struct.pack('<4sHHBBBBIII', b'T1V1', 320, 192, 9, q, 1, mask, 30, 1, 0)
    need(data[:28] == prefix + struct.pack('<I', zlib.crc32(prefix)), "T1 metadata")
    ps = packets(data, 28)
    need(ps[:3] == anchor, "different anchor packets")
    index = 3
    sizes = []
    for i in (0, 1):
        length = 1 if (mask >> i) & 1 else 3
        sizes.append(sum(len(p) for p in ps[index:index+length]))
        index += length
    need(index+9 == len(ps), "unexpected packet count")
    return dict(header_bytes=28, anchor_bytes=sum(map(len, anchor)), window_bytes=sizes,
                display_bytes=sum(map(len, ps[index:])), packets=len(ps))


def standalone(t1, data, expected_display, expected_before, negative):
    with tempfile.TemporaryDirectory() as tmp:
        d = Path(tmp)

        def decode(blob, success):
            (d/'test.t1').write_bytes(blob)
            p = subprocess.run([t1, 'decode', 'test.t1', 'display', 'before'], cwd=d,
                               stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=30)
            if success:
                need(p.returncode == 0, p.stderr.decode())
                need((d/'display').read_bytes() == expected_display, "standalone display")
                need((d/'before').read_bytes() == expected_before, "coding reconstruction")
                (d/'display').unlink()
                (d/'before').unlink()
            else:
                need(p.returncode == 1 and not (d/'display').exists() and
                     not (d/'before').exists(), "invalid stream accepted")

        decode(data, True)
        if negative:
            altered = bytearray(data)
            altered[11] = 4
            struct.pack_into('<I', altered, 24, zlib.crc32(altered[:24]))
            decode(altered, False)
            for x in (data[:21], data[:-1], data+b'\0'):
                decode(x, False)
            # Metadata, first anchor, first window, and final display CRCs.
            first_window = 28+sum(len(p) for p in packets(data, 28)[:3])
            for index in (16, 36, first_window+8, len(data)-1):
                x = bytearray(data)
                x[index] ^= 1
                decode(x, False)


def run(gal, t1, stimulus, folder):
    need(sha(HERE/'protocol.json') == FROZEN, "protocol changed")
    need(sha(HERE/'stimulus.cpp') == PLAN['stimulus_source'], "stimulus changed")
    folder.mkdir()
    subprocess.run([t1, 'test'], check=True)
    verified = {}
    for name, expected in PLAN['clips'].items():
        raw = folder/(name+'.yuv')
        subprocess.run([stimulus, name, raw], check=True)
        need(sha(raw) == expected and raw.stat().st_size == FRAME*9, "source mismatch")
        for q in PLAN['q']:
            ident = name+str(q)
            d = folder/ident
            d.mkdir()
            subprocess.run([gal, 'encode-super', raw, d/'11.x', '320', '192', '9', str(q)], check=True)
            subprocess.run([gal, 'decode', d/'11.x', d/'coding'], check=True)
            subprocess.run([gal, 'refine', d/'11.x', d/'12.x', raw], check=True)
            subprocess.run([gal, 'repack', d/'12.x', d/'14.x'], check=True)
            subprocess.run([gal, 'decode', d/'14.x', d/'gal.raw'], check=True)
            subprocess.run([t1, 'pack', raw, d/'14.x', d/'trial'], check=True)
            original = (d/'14.x').read_bytes()
            parts = packets(original, 16)
            need(len(parts) == 18, "bad original packet count")
            prefix = parts[:3]
            before = (d/'coding').read_bytes()
            ref = (d/'gal.raw').read_bytes()
            need(len(ref) == len(before) == FRAME*9, "raw lengths")
            def anchors(data):
                return [digest(data[t*FRAME:(t+1)*FRAME]) for t in (0, 8, 4)]
            row = dict(anchor_packets=[digest(p) for p in prefix],
                       anchor_reconstructions=anchors(before),
                       selected=int((d/'trial/chosen').read_text()),
                       original=dict(bytes=len(original), stream=digest(original),
                                     display=digest(ref)), alternatives=[])
            for mask in range(4):
                root = d/'trial'/str(mask)
                data = root.with_suffix('.t1').read_bytes()
                display = root.with_suffix('.raw').read_bytes()
                recon = root.with_suffix('.pre').read_bytes()
                need(len(display) == len(recon) == FRAME*9 and
                     anchors(recon) == row['anchor_reconstructions'], "anchor mismatch")
                standalone(t1, data, display, recon, ident=='A20' and mask in (0, 3))
                sizes = audit_stream(data, q, mask, prefix)
                row['alternatives'].append(dict(sizes, mask=mask, bytes=len(data),
                                                stream=digest(data), display=digest(display),
                                                coding=digest(recon)))
            verified[ident] = row
            print(ident, 'standalone, anchors and packet checks passed', flush=True)
    (folder/'verified.json').write_text(json.dumps(verified, indent=2)+'\n')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ('gal', 't1', 'stimulus', 'folder'):
        parser.add_argument(key, type=Path)
    args = parser.parse_args()
    run(args.gal.resolve(), args.t1.resolve(), args.stimulus.resolve(), args.folder.resolve())
