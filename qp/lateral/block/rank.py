"""Offline verification and ranking. No third-party dependencies."""
from collections import Counter, defaultdict
import json
from pathlib import Path
from statistics import fmean, median
import sys

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'reverse'))
import score as old

METHODS=old.METHODS+('block',)
CASES=old.CASES+('moving18','density','ladder','mixed','churn')
SPARSE=('sweep','switch','bend','scattered')
REPEATS=len(METHODS)
COUNT=REPEATS*old.FRAMES


def summarize(rows):
    sets=defaultdict(list)
    for r in rows:
        sets[r['case'],r['method']].append(r)
    assert set(sets)=={(c,m) for c in CASES for m in METHODS}
    cells={c:{} for c in CASES}
    for (c,m),data in sorted(sets.items()):
        assert len(data)==COUNT
        assert {(r['repeat'],r['frame']) for r in data}=={
            (i,j) for i in range(REPEATS) for j in range(old.FRAMES)}
        assert all(0 <= r['projections'] <= 16 for r in data)
        wall=[r['ns'] for r in data]
        first=[r['ns'] for r in data if not r['frame']]
        proj=[r['projections'] for r in data]
        cells[c][m]=dict(checked_us=old.quantiles(wall),first_us=median(first)/1e3,
            mean_us=fmean(wall)/1e3, statuses=dict(Counter(str(r['status']) for r in data)),
            exact=dict(Counter(r['gate'] for r in data)),
            verified=sum(r['status']==0 and r['gate']=='ok' for r in data),
            stock_fallback=sum(r['fallback'] for r in data),
            sparse_misses=sum(r['miss'] for r in data),
            block_calls=sum(j>0 for j in proj), projections=sum(proj),
            max_projections=max(proj), maxima={
                k:max((r[k] for r in data if k in r),default=None) for k in old.METRICS})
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
            assert 0<=d['stock_fallback']<=(COUNT if m in ('reverse','block') else 0)
            assert 0<=d['sparse_misses']<=d['block_calls']<=(COUNT if m=='block' else 0)
            assert 0<=d['max_projections']<=16
            assert d['block_calls']<=d['projections']<=d['block_calls']*d['max_projections']
            ok=d['statuses']=={'0':COUNT} and d['exact']=={'ok':COUNT}
            assert (d['verified']==COUNT)==ok and 0<=d['verified']<=COUNT
            if ok:
                assert set(d['maxima'])==set(old.METRICS)
                assert all(0<=v<=1.e-6 for v in d['maxima'].values())
                if m!='block':
                    eligible.append(m)
        b=table['block']
        result[c]=None
        if (b['verified']!=COUNT or 'xqp' not in eligible
                or not any(m.startswith('hp_') for m in eligible)
                or (c in SPARSE and 'reverse' not in eligible)):
            continue
        best=[min(eligible,key=lambda m:table[m]['checked_us'][i]) for i in [0,1]]
        ratios=[table[m]['checked_us'][i]/b['checked_us'][i] for i,m in enumerate(best)]
        outcome=dict(fastest=best,ratios=ratios)
        if c in SPARSE:
            rel=[a/v for a,v in zip(b['checked_us'],table['reverse']['checked_us'])]
            outcome.update(relative_to_reverse=rel,passed=(
                not b['stock_fallback'] and rel[0]<=1.20 and rel[1]<=1.50))
        elif c!='churn':
            outcome['passed']=not b['stock_fallback'] and ratios[0]>=1.5 and ratios[1]>=1.25
        result[c]=outcome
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
