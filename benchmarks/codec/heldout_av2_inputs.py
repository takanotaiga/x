"""Canonical 128x96x5 I420 windows from the two pinned public Xiph prefixes."""
from pathlib import Path
import hashlib
import json
from heldout_near_inputs import W as PARENT_W, H as PARENT_H, FRAME, windows

W, H, N, START = 128, 96, 5, 9
SAMPLES = W * H * N * 3 // 2


def crop_window(raw):
    if len(raw) != FRAME*24:
        raise ValueError("expected 24 original 640x360 crops")
    out = bytearray()
    for t in range(START, START+N):
        offset = t*FRAME
        for div in (1,2,2):
            w, h = PARENT_W//div, PARENT_H//div
            width, height = W//div, H//div
            x0, y0 = (w-width)//2, (h-height)//2
            for y in range(y0, y0+height):
                begin = offset + y*w+x0
                out.extend(raw[begin:begin+width])
            offset += w*h
    if len(out) != SAMPLES:
        raise ValueError("bad I420 window length")
    return bytes(out)


def cases(inputs, parent, plan):
    if hashlib.sha256(parent.read_bytes()).hexdigest() != plan['parent_plan_sha256']:
        raise ValueError('changed Xiph source manifest')
    specs = json.loads(parent.read_text())['sources']
    for name, case in plan['cases'].items():
        spec = specs[name]
        pair = windows(Path(inputs)/(name+'.y4m'), spec)
        raw = crop_window(b''.join(pair))
        if spec['fps'] != case['fps'] or hashlib.sha256(raw).hexdigest() != case['raw_sha256']:
            raise ValueError('input differs from pre-registration')
        yield name, spec['fps'], raw
