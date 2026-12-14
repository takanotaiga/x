"""Offline replay arithmetic, no scientific packages needed."""
from collections import Counter
import json
import math
from pathlib import Path
from statistics import median, fmean
import sys

METHODS = ('xqp', 'osqp5', 'osqp25', 'osqp1p', 'osqp5p', 'osqp10p', 'osqp25p',
           'prox_dense', 'hp_dense_s9', 'hp_dense_s12', 'hp_dense_b12', 'reverse')
CASES = ('sweep', 'switch', 'bend', 'scattered', 'crowded')
METRICS = ('primal', 'normal', 'complement', 'stationarity', 'width')
REPEATS = len(METHODS)
FRAMES = 40


def quantiles(values):
    assert all(t > 0 for t in values)
    return [median(values)/1e3, sorted(values)[math.ceil(.95*len(values))-1]/1e3]


def summarize(rows):
    table = {case: {} for case in CASES}
    keys = {(r['case'], r['method']) for r in rows}
    assert keys == {(case, method) for case in CASES for method in METHODS}
    for case, method in sorted(keys):
        data = [r for r in rows if (r['case'], r['method']) == (case, method)]
        assert len(data) == REPEATS*FRAMES
        assert {(r['repeat'], r['frame']) for r in data} == {
            (i, j) for i in range(REPEATS) for j in range(FRAMES)}
        gates = Counter(r['gate'] for r in data)
        status = Counter(str(r['status']) for r in data)
        wall = [r['ns'] for r in data]
        raw = [r['raw'] for r in data]
        if method == 'reverse':
            assert set(raw) == {-1}
        else:
            assert all(a <= b for a, b in zip(raw, wall))
        verified = sum(r['gate']=='ok' and r['status']==0 for r in data)
        maxima = {key: max((r[key] for r in data if key in r), default=None)
                  for key in METRICS}
        table[case][method] = dict(
            verified=verified, statuses=dict(status), exact=dict(gates),
            fallback=sum(r['fallback'] for r in data), checked_us=quantiles(wall),
            raw_us=None if method=='reverse' else quantiles(raw), mean_us=fmean(wall)/1e3,
            first_us=median(r['ns'] for r in data if not r['frame'])/1e3,
            maxima=maxima)
    return table


def evaluate(table):
    assert set(table) == set(CASES)
    results = {}
    for case in CASES:
        cells = table[case]
        assert set(cells) == set(METHODS)
        eligible = []
        for method, d in cells.items():
            count = REPEATS * FRAMES
            assert sum(d['statuses'].values()) == sum(d['exact'].values()) == count
            assert 0 <= d['verified'] <= count
            assert 0 <= d['fallback'] <= (count if method=='reverse' else 0)
            assert 0 < d['checked_us'][0] <= d['checked_us'][1]
            assert d['first_us'] > 0 and d['mean_us'] > 0
            assert (d['raw_us'] is None) == (method=='reverse')
            if method!='reverse':
                assert all(0 < a <= b for a,b in zip(d['raw_us'],d['checked_us']))
            full = d['statuses']=={'0':count} and d['exact']=={'ok':count}
            assert (d['verified']==count) == full
            if full:
                assert set(d['maxima'])==set(METRICS)
                assert all(0 <= x <= 1e-6 for x in d['maxima'].values())
                if method!='reverse':
                    eligible.append(method)
        results[case] = None
        if ('xqp' not in eligible or not any(m.startswith('hp_') for m in eligible)
                or cells['reverse']['verified']!=count):
            continue
        fastest = [min(eligible, key=lambda m:cells[m]['checked_us'][i]) for i in range(2)]
        ratios = [cells[m]['checked_us'][i]/cells['reverse']['checked_us'][i]
                  for i,m in enumerate(fastest)]
        results[case] = dict(fastest=fastest, ratios=ratios,
                             passed=ratios[0]>=1.5 and ratios[1]>=1.25)
    return results


if __name__ == '__main__':
    if not __debug__:
        raise RuntimeError('Assertions required')
    run = json.loads(Path(sys.argv[1]).read_text())
    if len(sys.argv)>2:
        logs = [json.loads(s) for s in Path(sys.argv[2]).read_text().splitlines()]
        assert summarize(logs) == run['cells']
    assert min(run['idle'].values())>=.9
    assert evaluate(run['cells']) == run['ranking']
    print(json.dumps(run['ranking'], indent=2))
