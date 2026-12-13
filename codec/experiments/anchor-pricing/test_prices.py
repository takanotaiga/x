#!/usr/bin/env python3
"""Generated legal-stream checks; the reference executable never uses the patch."""
import argparse
from pathlib import Path
import subprocess
import tempfile


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("reference", type=Path)
    parser.add_argument("prototype", type=Path)
    args = parser.parse_args()
    ref = args.reference.resolve(strict=True)
    exp = args.prototype.resolve(strict=True)

    def run(*cmd):
        subprocess.run(list(map(str, cmd)), check=True, timeout=60)

    with tempfile.TemporaryDirectory() as td:
        t = Path(td)
        raw, orig, same, trial, repeat, smooth, pack, back, y1, y2 = (
            t/name for name in ("raw", "orig", "same", "trial", "repeat", "smooth", "pack",
                                "back", "y1", "y2"))
        for w, h, n, q in ((32, 32, 1, 24), (66, 50, 10, 28), (96, 70, 18, 20),
                           (34, 78, 11, 2), (96, 64, 11, 255)):
            raw.write_bytes(bytes((13*x + 3*y*y//16 + 6*k + 36*p + 50*((x+2*k)//7%2)
                                   + ((x*y+3*k)*71)%29) & 255
                                  for k in range(n) for p in range(3)
                                  for y in range(h if not p else h//2)
                                  for x in range(w if not p else w//2)))
            run(ref, "encode-super", raw, orig, w, h, n, q)
            run(exp, "encode-super", raw, same, w, h, n, q)
            if orig.read_bytes() != same.read_bytes():
                raise ValueError("unexpected change to encode-super")
            run(exp, "encode-priced", raw, trial, w, h, n, q)
            run(exp, "encode-priced", raw, repeat, w, h, n, q)
            if trial.read_bytes() != repeat.read_bytes() or trial.read_bytes()[:4] != b"GAL\x0b":
                raise ValueError("non-determinism or format change")
            run(ref, "refine", trial, smooth, raw)
            run(ref, "repack", smooth, pack)
            run(ref, "unpack", pack, back)
            if smooth.read_bytes() != back.read_bytes() or pack.read_bytes()[:4] != b"GAL\x0e":
                raise ValueError("lossy stream not exactly repacked")
            run(ref, "decode", smooth, y1)
            run(ref, "decode", pack, y2)
            if y1.read_bytes() != y2.read_bytes() or y1.stat().st_size != raw.stat().st_size:
                raise ValueError("display changed during entropy pass")
            print(w, h, n, q, "legal stream, stable old path, exact entropy inverse")


if __name__ == "__main__":
    main()

