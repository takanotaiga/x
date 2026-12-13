"""One pinned single-process Python/native replay. See LATERAL_PROTOCOL.md."""
import argparse
from collections import Counter, defaultdict
import csv
import gc
import importlib.metadata as meta
import json
import math
import os
from pathlib import Path
import platform
import resource
import signal
import statistics
import sys
from time import perf_counter_ns as now, sleep

import numpy as np

from lateral_audit import Audit, METRICS, selftest
from lateral_cases import N, FRAMES, build, digest, fixtures
from lateral_methods import Adapter, METHODS, load

REPEATS = 3


def smoke():
    selftest()
    # Different inputs from the timed fixtures. Confirm both objective-sign
    # conventions and stale-P detection under changed speed/curvature.
    cases = []
    for speed, curvature in [(8., -.01), (9., 0.), (10., .01)]:
        v = np.full(N, speed)
        k = np.full(N, curvature)
        frame = build(v, k, k, np.zeros(3), 0., 0.)
        cases.append((frame, Audit(frame)))
    for name in METHODS:
        s = Adapter(name)
        status = []
        try:
            for i, (frame, audit) in enumerate(cases):
                s.prepare(frame, i != 0)
                code, x, y = s.result()
                assert code == 'solved' and np.isfinite(x).all() and np.isfinite(y).all()
                if i == 1:
                    assert max(abs(x)) < 1e-6
                else:
                    assert (i-1) * x[0] > .01
                reason, _ = audit.check(x, y)
                status.append(reason)
        finally:
            s.close()
        print(name, *status, file=sys.stderr)
        if name.startswith('xqp'):
            assert status == ['ok']*3


def idle():
    affinity = os.sched_getaffinity(0)
    if len(affinity) != 1:
        raise RuntimeError('pin to one idle logical CPU')
    cpu = next(iter(affinity))

    def ticks():
        row = next(line for line in Path('/proc/stat').read_text().splitlines()
                   if line.startswith(f'cpu{cpu} '))
        a = list(map(int, row.split()[1:9]))
        return a[3], sum(a)
    i, t = ticks()
    sleep(1.)
    i2, t2 = ticks()
    ratio = (i2-i)/max(1, t2-t)
    if ratio < .85:
        raise RuntimeError(f'cpu{cpu} only {ratio:.0%} idle; no replay started')
    return cpu, ratio


def packet(name, mode, seq):
    # One lifetime per frame or sequence. Timing deliberately includes Python API
    # calls and owned output copies; independent validation is after the packet.
    s = None
    out = []
    gc.disable()
    try:
        for i, frame in enumerate(seq):
            start = now()
            changed = False
            if s is None:
                s = Adapter(name)
            else:
                changed = not np.array_equal(seq[i-1][0], frame[0])
            s.prepare(frame, changed)
            mid = now()
            status, x, y = s.result()
            if mode == 'fresh' or i+1 == len(seq):
                s.close()
                s = None
            stop = now()
            out.append((mid-start, stop-mid, status, x, y))
    finally:
        if s is not None:
            s.close()
        gc.enable()
    return out


def quantile(a, tail=False):
    val = sorted(a)[math.ceil(.95*len(a))-1] if tail else statistics.median(a)
    return round(val/1000., 4)


def aggregate(key, rows):
    assert len(rows) == REPEATS*FRAMES
    counts = Counter(r['gate'] for r in rows)
    ret = dict(zip(('case', 'mode', 'method'), key))
    ret.update(calls=len(rows), verified=counts.pop('ok', 0))
    ret['failures'] = ';'.join(f'{g}:{n}' for g, n in sorted(counts.items()))
    a = [r['prepare_ns'] for r in rows]
    b = [r['solve_ns'] for r in rows]
    c = [x+y for x, y in zip(a, b)]
    sub = [v for v, r in zip(c, rows) if r['frame']]
    for k, data in [('wall', c), ('prepare', a), ('solve', b), ('subsequent', sub)]:
        ret[k+'_p50_us'] = quantile(data)
        ret[k+'_p95_us'] = quantile(data, True)
    ret['first_p50_us'] = quantile([v for v, r in zip(c, rows) if not r['frame']])
    for k in METRICS:
        vals = [r[k] for r in rows if k in r]
        ret['max_'+k] = f'{max(vals):.8g}' if vals else ''
    return ret


def table(path, rows):
    with path.open('x', newline='') as f:
        writer = csv.DictWriter(f, list(rows[0]), lineterminator='\n')
        writer.writeheader()
        writer.writerows(rows)


def replay(output):
    signal.alarm(480)
    cpu, fraction = idle()
    groups = fixtures()
    hashes = {key: digest(seq) for key, seq in groups.items()}
    audits = {key: [Audit(frame) for frame in seq] for key, seq in groups.items()}
    results = defaultdict(list)
    # Rotate the first configuration, changing the phase each pass and group.
    for run in range(REPEATS+1):
        for c, (case, seq) in enumerate(groups.items()):
            for m, mode in enumerate(('fresh', 'reuse')):
                shift = (run*5+c*3+m) % len(METHODS)
                for name in METHODS[shift:] + METHODS[:shift]:
                    out = packet(name, mode, seq)
                    if digest(seq) != hashes[case]:
                        raise RuntimeError(f'{name} modified input')
                    if run == 0:
                        continue
                    for i, (prep, solve, status, x, y) in enumerate(out):
                        row = dict(case=case, mode=mode, method=name, repeat=run, frame=i,
                                   prepare_ns=prep, solve_ns=solve, gate=status)
                        if status == 'solved':
                            reason, vals = audits[case][i].check(x, y)
                            row['gate'] = reason
                            if vals is not None:
                                row.update(zip(METRICS, vals))
                        results[case, mode, name].append(row)
        print('completed pass', run, file=sys.stderr, flush=True)
    assert len(results) == len(groups)*2*len(METHODS)
    summary = [aggregate(k, results[k]) for k in sorted(results)]
    info = dict(cpu=cpu, idle_before=fraction, python=platform.python_version(), inputs=hashes,
                native_threads=1, versions={name: meta.version(name) for name in (
                    'osqp', 'piqp', 'proxsuite', 'numpy', 'scipy')})
    output.mkdir()
    (output/'replay.json').write_text(json.dumps(info, indent=2)+'\n')
    with (output/'measurements.jsonl').open('x') as f:
        for k in sorted(results):
            for row in results[k]:
                f.write(json.dumps(row, allow_nan=False)+'\n')
    table(output/'lateral.csv', summary)
    signal.alarm(0)


def main():
    a = argparse.ArgumentParser()
    a.add_argument('library', type=Path)
    group = a.add_mutually_exclusive_group(required=True)
    group.add_argument('--smoke', action='store_true')
    group.add_argument('--output', type=Path)
    args = a.parse_args()
    if not __debug__:
        raise RuntimeError('do not disable assertions')
    if not 0 < resource.getrlimit(resource.RLIMIT_AS)[0] <= 4*1024**3:
        raise RuntimeError('set ulimit -v 4194304')
    for name in ('OMP_NUM_THREADS', 'OPENBLAS_NUM_THREADS', 'MKL_NUM_THREADS'):
        if os.environ.get(name) != '1':
            raise RuntimeError(f'set {name}=1')
    load(args.library.resolve())
    if args.smoke:
        smoke()
    else:
        replay(args.output)


if __name__ == '__main__':
    main()
