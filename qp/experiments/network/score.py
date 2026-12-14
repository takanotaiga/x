"""Offline aggregate verification, including optional local call records."""
from collections import Counter, defaultdict
import json
import math
from pathlib import Path
from statistics import median, fmean
import sys

CASES=tuple(f'{f}{n}' for f in ('exchange','rolling','basket') for n in (24,80))
METHODS=('xqp','osqp5','osqp25','osqp1p','osqp5p','osqp10p','osqp25p',
         'prox_dense','hp_dense_s9','hp_dense_s12','hp_dense_b12','network')
METRICS=('primal','normal','complement','stationarity','width')
FRAMES=24
REPEATS=len(METHODS)
COUNT=FRAMES*REPEATS


def summarize(rows):
    grouped=defaultdict(list)
    for r in rows:
        grouped[r['case'],r['method']].append(r)
    assert set(grouped)=={(c,m) for c in CASES for m in METHODS}
    cells={c:{} for c in CASES}
    for (c,m),data in sorted(grouped.items()):
        assert len(data)==COUNT
        assert {(r['repeat'],r['frame']) for r in data}=={
            (i,j) for i in range(REPEATS) for j in range(FRAMES)}
        wall=sorted(r['ns'] for r in data)
        assert wall[0]>0
        cells[c][m]=dict(
            checked_us=[median(wall)/1e3,wall[math.ceil(.95*COUNT)-1]/1e3],
            first_us=median(r['ns'] for r in data if not r['frame'])/1e3,
            mean_us=fmean(wall)/1e3,
            statuses=dict(Counter(str(r['status']) for r in data)),
            exact=dict(Counter(r['gate'] for r in data)),
            verified=sum(r['status']==0 and r['gate']=='ok' for r in data),
            fallback=sum(r['fallback'] for r in data),
            proposals=sum(r['steps'] for r in data),max_steps=max(r['steps'] for r in data),
            eliminated=sum(r['eliminated'] for r in data if not r['fallback']),
            residual_rows=sum(r['residual_rows'] for r in data if not r['fallback']),
            maxima={k:max((r[k] for r in data if k in r),default=None) for k in METRICS})
    return cells


def rank(cells):
    assert set(cells)==set(CASES)
    result={}
    for c in CASES:
        table=cells[c]
        assert set(table)==set(METHODS)
        eligible=[]
        for m,d in table.items():
            assert 0<d['checked_us'][0]<=d['checked_us'][1]
            assert d['first_us']>0 and d['mean_us']>0
            assert sum(d['statuses'].values())==sum(d['exact'].values())==COUNT
            assert 0<=d['fallback']<=(COUNT if m=='network' else 0)
            assert 0<=d['max_steps']<=(24 if m=='network' else 0)
            assert 0<=d['proposals']<=COUNT*d['max_steps']
            ok=d['statuses']=={'0':COUNT} and d['exact']=={'ok':COUNT}
            assert (d['verified']==COUNT)==ok and 0<=d['verified']<=COUNT
            if ok:
                assert set(d['maxima'])==set(METRICS)
                assert all(0<=v<=1.e-6 for v in d['maxima'].values())
                if m!='network':
                    eligible.append(m)
        candidate=table['network']
        result[c]=None
        if (candidate['verified']!=COUNT or 'xqp' not in eligible
                or not any(m.startswith('hp_') for m in eligible)):
            continue
        best=[min(eligible,key=lambda m:table[m]['checked_us'][i]) for i in (0,1)]
        ratios=[table[m]['checked_us'][i]/candidate['checked_us'][i]
                for i,m in enumerate(best)]
        result[c]=dict(fastest=best,ratios=ratios,passed=(
            not candidate['fallback'] and ratios[0]>=1.5 and ratios[1]>=1.25))
    return result


if __name__=='__main__':
    if not __debug__:
        raise RuntimeError('assertions required')
    doc=json.loads(Path(sys.argv[1]).read_text())
    if len(sys.argv)>2:
        with Path(sys.argv[2]).open() as f:
            assert summarize(json.loads(s) for s in f)==doc['cells']
    assert min(doc['idle'].values())>=.9
    assert rank(doc['cells'])==doc['ranking']
    print(json.dumps(doc['ranking'],indent=2))
