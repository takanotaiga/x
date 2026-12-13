#!/usr/bin/env python3
"""Check framing independently of the C++ decoder and audit P-picture costs."""
import json
from pathlib import Path
import struct
import sys
import zlib

def require(ok, why):
    if not ok:
        raise ValueError(why)


def inventory(path):
    """Read the frozen experiment's GAL14 or GAF14 file, not general input."""
    require(16 <= path.stat().st_size <= 96_000_000, "bad packet file size")
    b = path.read_bytes()
    require(b[:4] in (b"GAL\x0e", b"GAF\x0e"), "expected GAL14 or GAF14")
    active = b[:3] == b"GAF"
    require(zlib.crc32(b[:12]) == int.from_bytes(b[12:16], "little"), "header CRC")
    w, h = struct.unpack_from("<HH", b, 4)
    n = int.from_bytes(b[8:11], "little")
    require(32 <= min(w, h) <= max(w, h) <= 4096 and not (w | h) & 1 and w*h <= 3_000_000
            and 0 < n <= 64 and w*h*n*3//2 <= 80_000_000 and b[11], "geometry")
    nodes = ((w+255)//256+1)*((h+255)//256+1)
    pos = 16
    shown = 0
    frame = [0]*n
    filters = [0]*n
    sides = [0]*n

    def packet(limit, field=False):
        nonlocal pos
        require(pos+8 <= len(b), "missing packet")
        count, crc = struct.unpack_from("<II", b, pos)
        require(1 <= count <= limit and pos+8+count <= len(b), "bad packet size")
        payload = b[pos+8:pos+8+count]
        pos += 8+count
        require(crc == zlib.crc32(payload), "payload CRC")
        if field:
            require(payload == b"\x00" or (payload[0] == 1 and count == 1+nodes*4), "grid framing")
            require(all(abs(z[0]) <= 16384 for z in struct.iter_unpack("<h", payload[1:])), "range")
        else:
            require(count >= 5 and payload[0] == 0, "range header")
        return 8+count

    def picture(k):
        frame[k] = packet(w*h*12+32768)

    def show(k):
        nonlocal shown
        require(k == shown, "non-monotone display")
        if k >= 2:
            filters[k-2] = packet(8192)
        shown += 1

    def middle(i, j):
        if j-i > 1:
            k = (i+j)//2
            picture(k)
            middle(i, k)
            show(k)
            middle(k, j)

    picture(0)
    show(0)
    for i in range(0, n-1, 8):
        j = min(n-1, i+8)
        if active:
            sides[j] = packet(1+nodes*4, field=True)
        picture(j)
        middle(i, j)
        show(j)
    for i in range(max(0, n-2), n):
        filters[i] = packet(8192)
    require(shown == n and pos == len(b) and min(frame+filters) > 0, "trailing or missing data")
    return dict(width=w, height=h, frames=n, q=b[11], bytes=pos,
                picture=frame, filter=filters, field=sides)


def choices(path, current):
    records = []
    q = current["q"]
    charged = [k for k, b in enumerate(current["field"]) if b]
    for line in path.read_text().splitlines():
        label, *vals = line.split()
        require(label == "field", "unexpected diagnostic")
        k, off, err0, on, err1, chosen, side = map(int, vals)
        records.append(dict(frame=k, off_bytes=off, off_sse=err0, on_bytes=on, on_sse=err1,
                            selected=chosen, side=side))
    require([r["frame"] for r in records] == charged, "missing P trial")
    for r in records:
        verify_choice(r, current, q)
    return records


def verify_choice(r, current, q):
    k, chosen = r["frame"], r["selected"]
    w, h = current["width"], current["height"]
    on_size = 9+4*((w+255)//256+1)*((h+255)//256+1)
    require(r["off_bytes"] >= 9+13 and r["on_bytes"] >= on_size+13, "side accounting")
    require(0 <= min(r["off_sse"],r["on_sse"]) and
            max(r["off_sse"],r["on_sse"]) <= 65025*w*h*3//2, "SSE bounds")
    cost = lambda key: 6400*r[key+"_sse"] + 21*(11*q)**2*r[key+"_bytes"]
    require(chosen == int(cost("on") < cost("off")), "incorrect fallback")
    require(r["side"] == current["field"][k] == (on_size if chosen else 9), "incorrect field charge")
    actual = current["picture"][k]+current["field"][k]
    require(actual == r["on_bytes" if chosen else "off_bytes"], "emitted vs priced P bytes")


if __name__ == "__main__":
    if len(sys.argv) not in (2, 3):
        raise SystemExit("usage: python3 inspect_gaf.py INPUT.x [FIELD_TRACE]")
    report = inventory(Path(sys.argv[1]))
    if len(sys.argv) == 3:
        report["trials"] = choices(Path(sys.argv[2]), report)
    print(json.dumps(report, indent=2))

