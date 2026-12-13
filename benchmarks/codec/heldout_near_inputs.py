"""Prepare canonical I420 windows. No encoding or metric calculation."""
import hashlib
from pathlib import Path

W, H, N = 640, 360, 12
FRAME = W * H * 3 // 2


def windows(path, spec):
    """Accept an original Xiph Y4M file or a byte-exact first-24-frame prefix."""
    w, h = spec['width'], spec['height']
    frames = []
    header_hash, raw_hash = hashlib.sha256(), hashlib.sha256()
    with path.open('rb') as f:
        header = f.readline(1024)
        if not header.startswith(b'YUV4MPEG2 ') or not header.endswith(b'\n'):
            raise ValueError("invalid Y4M header")
        header_hash.update(header)
        for _ in range(2*N):
            label = f.readline(1024)
            if not label.startswith(b'FRAME') or not label.endswith(b'\n'):
                raise ValueError("missing Y4M frame")
            header_hash.update(label)
            buf = f.read(w*h*3//2)
            if len(buf) != w*h*3//2:
                raise ValueError("short Y4M frame")
            raw_hash.update(buf)
            header_hash.update(buf)
            frame = bytearray()
            pos = 0
            for s in (1,2,2):
                sw, sh, tw, th = w//s, h//s, W//s, H//s
                left, top = (sw-tw)//2, (sh-th)//2
                for y in range(top, top+th):
                    start = pos + y*sw + left
                    frame.extend(buf[start:start+tw])
                pos += sw*sh
            if len(frame) != FRAME:
                raise ValueError("crop geometry changed")
            frames.append(frame)
    if header_hash.hexdigest() != spec['prefix_y4m_sha256'] or raw_hash.hexdigest() != spec['prefix_raw_sha256']:
        raise ValueError("source hash mismatch")
    return b''.join(frames[:N]), b''.join(frames[N:])


def stress():
    """Synthetic out-of-distribution control: translating texture, independent noise and cut."""
    seed = 0x4C414738
    def noise():
        nonlocal seed
        seed = (1664525*seed + 1013904223) & 0xffffffff
        return seed >> 24
    buf = bytearray()
    for t in range(N):
        if t in (0,6):
            texture = bytes(noise() for _ in range(W*H))
        for y in range(H):
            shift = (5*t if t < 6 else -7*t) % W
            row = texture[y*W:(y+1)*W]
            row = row[shift:] + row[:shift]
            buf.extend(16 + ((3*a + noise())*219//1020) for a in row)
        buf.extend(96 + (noise() >> 2) for _ in range(W*H//2))
    return bytes(buf)


def cases(folder, sources):
    for name, spec in sources.items():
        if name == 'seeded_stress':
            yield name, spec['fps'], stress()
        else:
            path = Path(folder) / (name+'.y4m')
            for i, raw in enumerate(windows(path, spec)):
                yield name + '-' + str(i*N), spec['fps'], raw
