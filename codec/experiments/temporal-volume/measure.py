"""Score the verified synthetic T1 outputs; never invokes an encoder."""
import argparse
import json
import math
import re
import subprocess
from pathlib import Path
from verify import FRAME, FROZEN, HERE, PLAN, need, sha


def quality(raw, decoded, ffmpeg):
    ref, trial = raw.read_bytes(), decoded.read_bytes()
    need(len(ref) == len(trial) == FRAME*9, "display geometry")
    sse = sum((x-y)*(x-y) for x, y in zip(ref, trial))
    fmt = ['-threads', '1', '-f', 'rawvideo', '-pix_fmt', 'yuv420p',
           '-s', '320x192', '-framerate', '30', '-i']
    cmd = [ffmpeg, '-hide_banner', '-filter_threads', '1', '-filter_complex_threads', '1',
           *fmt, raw, *fmt, decoded, '-lavfi', 'ssim', '-threads', '1', '-f', 'null', '-']
    result = subprocess.run(cmd, text=True, capture_output=True, check=True)
    values = re.findall(r"SSIM Y:.*? All:([0-9.]+)", result.stderr)
    need(len(values) == 1, "SSIM summary missing")
    return dict(sse=sse, psnr=10*math.log10(255**2*len(ref)/sse), ssim=float(values[0]))


def measure(folder, ffmpeg):
    need(sha(HERE/'protocol.json') == FROZEN, "changed settings")
    source = folder/'verified.json'
    rows = json.loads(source.read_text())
    ids = [name+str(q) for name in PLAN["clips"] for q in PLAN["q"]]
    need(list(rows) == ids, "complete the verification pass first")
    # No measurement until all input, anchor-check and decoded output
    # manifests are present and point to unchanged artifacts.
    todo = []
    for ident in ids:
        row, d = rows[ident], folder/ident
        raw = folder/(ident[0]+'.yuv')
        need(sha(raw) == PLAN["clips"][ident[0]], "changed stimulus")
        need(len(row["alternatives"]) == 4 and 0 <= row["selected"] < 4, "missing option")
        checks = [(row["original"], d/'14.x', d/'gal.raw')]
        for mask, data in enumerate(row["alternatives"]):
            root = d/'trial'/str(mask)
            need(sha(root.with_suffix('.pre')) == data["coding"], "coding mismatch")
            checks.append((data, root.with_suffix('.t1'), root.with_suffix('.raw')))
        for data, bitstream, display in checks:
            need(sha(bitstream) == data["stream"] and bitstream.stat().st_size == data["bytes"] and
                 sha(display) == data["display"], "changed alternative")
            todo.append((data, raw, display))
    for data, raw, display in todo:
        data.update(quality(raw, display, ffmpeg))
    version = subprocess.check_output([ffmpeg, "-version"], text=True).splitlines()[0]
    return dict(protocol=FROZEN, manifest=sha(source), ffmpeg=version, points=rows)


if __name__ == '__main__':
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("folder", type=Path)
    cli.add_argument("--ffmpeg", default="ffmpeg")
    args = cli.parse_args()
    print(json.dumps(measure(args.folder, args.ffmpeg), indent=2))
