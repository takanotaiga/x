"""Native peripheral crops, excluding the center windows tested earlier."""
from pathlib import Path
import hashlib
import json
from heldout_near_inputs import windows

W,H,N = 256,144,12
SIZE = W*H*3//2


def extract(inputs, parent, spec):
    src = Path(inputs)/(spec['source']+'.y4m')
    info = json.loads(parent.read_text())['sources'][spec['source']]
    w,h = info['width'],info['height']
    windows(src,info)  # verifies original headers and 24 full-frame raw hash
    start,x,y = spec['start'],spec['x'],spec['y']
    if not (0 <= start <= 24-N and x%2 == y%2 == 0 and 0 <= x <= w-W and 0 <= y <= h-H):
        raise ValueError('invalid native crop')
    result = bytearray()
    with src.open('rb') as f:
        f.readline()
        for t in range(start+N):
            f.readline()
            buf = f.read(w*h*3//2)
            if t<start:
                continue
            base = 0
            for div in (1,2,2):
                for row in range(y//div,(y+H)//div):
                    pos = base + row*(w//div)+x//div
                    result.extend(buf[pos:pos+W//div])
                base += w*h//(div*div)
    if len(result) != SIZE*N:
        raise ValueError('bad crop length')
    return bytes(result)
