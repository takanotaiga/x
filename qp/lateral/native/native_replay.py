"""Two native API races on a fixed fixture. Independent validation is untimed."""
import argparse
from collections import Counter, defaultdict
import csv
import ctypes as ct
from hashlib import sha256
from importlib.metadata import version
import json
import math
import os
from pathlib import Path
import platform
import resource
import signal
import statistics
import sys
import tempfile
import time

import numpy as np

import stage_check
from lateral_audit import Audit, selftest, METRICS
from lateral_cases import build, trajectory, digest, fixtures, N, FRAMES

BASE = Path(__file__).resolve().parent
DENSE = ('xqp', 'osqp5', 'osqp25', 'osqp1p', 'osqp5p', 'osqp10p', 'osqp25p',
         'prox_dense', 'hp_dense_s9', 'hp_dense_s12', 'hp_dense_b12')
STAGE = ('hp_ocp_s9', 'hp_ocp_s12', 'hp_ocp_b12')
METHODS = DENSE + STAGE
MODES = ('fresh', 'reset', 'reuse')
SCOPES = ('dense', 'horizon')


def idle():
    (cpu,) = os.sched_getaffinity(0)

    def read():
        row = next(s for s in Path('/proc/stat').read_text().splitlines()
                   if s.startswith(f'cpu{cpu} '))
        ticks = list(map(int, row.split()[1:9]))
        return ticks[3], sum(ticks)
    i1, t1 = read()
    time.sleep(1.)
    i2, t2 = read()
    frac = (i2-i1)/max(1, t2-t1)
    if frac < .85:
        raise RuntimeError('CPU too busy; replay not started')
    return cpu, frac


def load(path):
    # OSQP is called via native C exports of its wheel. Keep the GIL for
    # any diagnostic callbacks built into the binary.
    lib = ct.PyDLL(str(path.resolve()))
    lib.native_packet.restype = ct.c_int
    lib.native_packet.argtypes = [ct.c_int]*4 + [ct.c_void_p]*4
    return lib


def inputs(seq, raw):
    a = np.array([np.concatenate([v.ravel(order='F') for v in frame]) for frame in seq])
    b = np.array([np.concatenate([*t[:4], t[4:]]) for t in raw])
    for i, f in enumerate(seq):
        assert np.array_equal(f[2], seq[0][2])
        assert np.array_equal(f[2], np.vstack((np.eye(N), np.eye(N)-np.eye(N, k=-1))))
        assert np.all(f[0] == f[0].T)
        assert a[i].size == 7750 and b[i].size == 155
    return a, b


def packet(lib, data, audit, key, timed=False):
    scope, case, mode, method = key
    n = len(audit)
    a = data[SCOPES.index(scope)]
    assert a.dtype == np.float64 and a.flags.c_contiguous
    assert a.shape == (n, 7750 if scope == 'dense' else 155)
    status = np.full(n, -1, np.int32)
    xy = np.full((n, 3*N), np.nan)
    parts = np.full((n, 2), -1, np.int64)
    before = sha256(a).digest()
    result = lib.native_packet(METHODS.index(method), MODES.index(mode), SCOPES.index(scope),
                               n, a.ctypes.data, xy.ctypes.data,
                               parts.ctypes.data if timed else None, status.ctypes.data)
    if result or sha256(a).digest() != before:
        raise RuntimeError((key, result))
    assert (parts > 0).all() if timed else (parts == -1).all()
    rows = []
    for i, code in enumerate(status):
        row = dict(scope=scope, case=case, mode=mode, method=method, frame=i,
                   status=int(code), gate=f'status_{code}')
        if timed:
            row.update(prepare_ns=int(parts[i, 0]), solve_ns=int(parts[i, 1]))
        if code == 0:
            x, y = xy[i, :N], xy[i, N:]
            row['gate'], values = audit[i].check(x, y)
            if values is not None:
                row.update(zip(METRICS, values))
                row['first'] = float(x[0])
        rows.append(row)
    return rows


def smoke(lib):
    selftest()
    raw = []
    for v, k in [(8., -.01), (9., 0.), (10., .01)]:
        raw.append((np.full(N, v), np.full(N, k), np.full(N, k), np.zeros(3), 0., 0.))
    seq = [build(*z) for z in raw]
    data, audits = inputs(seq, raw), [Audit(f) for f in seq]
    for scope in SCOPES:
        for mode in MODES:
            for method in (DENSE if scope == 'dense' else METHODS):
                key = scope, 'smoke', mode, method
                rows = packet(lib, data, audits, key)
                print(*key, *(r['gate'] for r in rows), file=sys.stderr, flush=True)
                if method == 'xqp':
                    assert all(r['gate'] == 'ok' for r in rows)
                for i, r in enumerate(rows):
                    if r['gate'] == 'ok':
                        assert abs(r['first']) < 1.e-6 if i == 1 else (i-1)*r['first'] > .01


def ranking(rows, reference):
    data = defaultdict(list)
    for r in rows:
        key = tuple(r[k] for k in ('scope', 'case', 'mode', 'method'))
        data[key].append(r)
    summary = []
    for key in sorted(data):
        records = data[key]
        timed = 'prepare_ns' in records[0]
        count = 3 if timed else 1
        assert len(records) == count*FRAMES
        assert {(r['repeat'], r['frame']) for r in records} == {
            (j, i) for j in range(1, count+1) for i in range(FRAMES)}
        row = dict(zip(('scope', 'case', 'mode', 'method'), key))
        c = Counter(r['gate'] for r in records)
        row.update(calls=len(records), verified=c.pop('ok', 0))
        row['failures'] = ';'.join(f'{k}:{v}' for k, v in sorted(c.items()))
        if timed:
            p = [r['prepare_ns'] for r in records]
            s = [r['solve_ns'] for r in records]
            total = [a+b for a, b in zip(p, s)]
            for name, values in [('wall', total), ('prepare', p), ('solve', s),
                                 ('subsequent', [z for z, r in zip(total, records) if r['frame']])]:
                row[name+'_p50_us'] = statistics.median(values)/1000.
                row[name+'_p95_us'] = sorted(values)[math.ceil(.95*len(values))-1]/1000.
            row['first_p50_us'] = statistics.median(
                z for z, r in zip(total, records) if not r['frame'])/1000.
            diff = [abs(r['first']-reference[key[1], r['frame']]) for r in records
                    if r['gate'] == 'ok' and (key[1], r['frame']) in reference]
            row['paired_first_commands'] = len(diff)
            row['max_first_difference'] = f'{max(diff):.8g}' if diff else ''
        for k in METRICS:
            vals = [r[k] for r in records if k in r]
            row['max_'+k] = f'{max(vals):.8g}' if vals else ''
        summary.append(row)
    return summary


def write_csv(path, entries):
    with path.open('x', newline='') as f:
        out = csv.DictWriter(f, fieldnames=list(entries[0]), lineterminator='\n')
        out.writeheader()
        out.writerows(entries)


def run(lib, output):
    if output.exists():
        raise FileExistsError(output)
    if not 0 < resource.getrlimit(resource.RLIMIT_AS)[0] <= 4*1024**3:
        raise RuntimeError('apply address-space limit')
    for k in ('OMP_NUM_THREADS', 'OPENBLAS_NUM_THREADS', 'MKL_NUM_THREADS'):
        if os.environ.get(k) != '1':
            raise RuntimeError('require single-thread settings')
    signal.alarm(480)
    selftest()
    groups = fixtures()
    pin = json.loads((BASE.parent/'replay.json').read_text())['inputs']
    assert {k:digest(v) for k, v in groups.items()} == pin
    with tempfile.TemporaryDirectory() as tmp:
        stage_check.validate(stage_check.compile_model(Path(tmp)))
    data = {c: inputs(seq, [trajectory(c, i) for i in range(FRAMES)])
            for c, seq in groups.items()}
    audits = {c: [Audit(f) for f in seq] for c, seq in groups.items()}

    pre, blocked = [], set()
    for case in groups:
        for mode in MODES:
            for method in STAGE:
                key = 'horizon', case, mode, method
                rows = packet(lib, data[case], audits[case], key)
                if any(r['gate'] != 'ok' for r in rows):
                    blocked.add(key)
                pre.extend(dict(r, repeat=1) for r in rows)
    cpu, idle_before = idle()
    print('Preflight complete. CPU idle:', idle_before, file=sys.stderr, flush=True)
    measured = []
    for rep in range(4):
        for si, scope in enumerate(SCOPES):
            for ci, case in enumerate(groups):
                for mi, mode in enumerate(MODES):
                    methods = DENSE if not si else METHODS
                    shift = (rep*5 + ci*3 + mi + si*2) % len(methods)
                    for method in methods[shift:] + methods[:shift]:
                        key = scope, case, mode, method
                        if key in blocked:
                            continue
                        rows = packet(lib, data[case], audits[case], key, timed=bool(rep))
                        if rep:
                            measured.extend(dict(r, repeat=rep) for r in rows)
        print('Finished pass', rep, file=sys.stderr, flush=True)

    reference = {(r['case'],r['frame']):r['first'] for r in measured
                 if r['scope']=='dense' and r['method']=='xqp' and r['mode']=='fresh'
                 and r['repeat']==1 and r['gate']=='ok'}
    summary = ranking(measured, reference)
    assert len(summary) + len(blocked) == len(MODES)*len(groups)*(len(DENSE)+len(METHODS))
    meta = dict(cpu=cpu, idle_before=idle_before, python=platform.python_version(),
                versions={k:version(k) for k in ('osqp','proxsuite','numpy','scipy','cmeel-eigen')},
                inputs=pin, measured_calls=len(measured), preflight_calls=len(pre),
                elapsed_limit_s=480, address_space_bytes=resource.getrlimit(resource.RLIMIT_AS)[0])
    output.mkdir()
    for filename, rows in [('measured', measured), ('preflight', pre)]:
        with (output/(filename+'.jsonl')).open('x') as f:
            for r in rows:
                f.write(json.dumps(r, allow_nan=False)+'\n')
    write_csv(output/'native.csv', summary)
    write_csv(output/'preflight.csv', ranking(pre, {}))
    (output/'native.json').write_text(json.dumps(meta, indent=2)+'\n')
    signal.alarm(0)


if __name__ == '__main__':
    if not __debug__:
        raise RuntimeError('do not disable assertions')
    parser = argparse.ArgumentParser()
    parser.add_argument('library', type=Path)
    group = parser.add_mutually_exclusive_group(required=True)
    group.add_argument('--smoke', action='store_true')
    group.add_argument('--output', type=Path)
    args = parser.parse_args()
    lib = load(args.library)
    smoke(lib) if args.smoke else run(lib, args.output)
