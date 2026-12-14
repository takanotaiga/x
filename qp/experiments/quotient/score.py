"""Check all aggregate counts and the predeclared thresholds offline."""
from collections import Counter
import json
from pathlib import Path
import sys

FAMILIES=('ordinary','scaled','linked','stiff','extreme','hidden')
METHODS=('quotient','network','stock')
SIZES=(12,24)
COUNT=8
METRICS=('primal','normal','complement','stationarity','width')


def summarize(rows):
    assert len(rows)==len(FAMILIES)*len(SIZES)*COUNT
    assert {(r['family'],r['size'],r['index']) for r in rows}=={
        (f,n,i) for f in FAMILIES for n in SIZES for i in range(COUNT)}
    out={}
    for family in FAMILIES:
        data=[r for r in rows if r['family']==family]
        calls={}
        for method in METHODS:
            group=[r[method] for r in data]
            checked=[v for v in group if v['status']=='ok']
            good=[v for v in checked if v['gate']=='ok']
            calls[method]=dict(status=dict(Counter(v['status'] for v in group)),
                verified=len(good),by_size=[sum(
                    r['size']==n and r[method]['gate']=='ok' for r in data) for n in SIZES],
                returned=len(checked),exact=dict(Counter(v['gate'] for v in checked)),
                maxima={k:max((v['metrics'][k] for v in good),default=None) for k in METRICS})
        extra=sum(r['quotient']['gate']!='ok' and r['stock']['gate']=='ok' for r in data)
        out[family]=dict(methods=calls,strict_witnesses=sum(r['ready'] for r in data),
            max_sweeps=max(r['sweeps'] for r in data),
            normalized_stock_calls=sum(r['fallback'] for r in data),
            normalized_stock_verified=sum(r['fallback'] and r['quotient']['gate']=='ok'
                                           for r in data),
            stock_only=extra,
            rejected_lifts=dict(Counter(r['lift_gate'] for r in data
                                                if 'lift_gate' in r)))
    return out


def verdict(cells):
    assert set(cells)==set(FAMILIES)
    failures=[]
    for f,d in cells.items():
        assert 0<=d['strict_witnesses']<=2*COUNT and 0<=d['max_sweeps']<=128
        assert set(d['methods'])==set(METHODS)
        for m,v in d['methods'].items():
            assert sum(v['status'].values())==2*COUNT
            assert v['status'].get('ok',0)==v['returned']==sum(v['exact'].values())
            assert v['verified']==v['exact'].get('ok',0)==sum(v['by_size'])
            assert all(0<=z<=COUNT for z in v['by_size'])
            assert set(v['maxima'])==set(METRICS)
            if v['verified']:
                assert all(0<=z<=1.e-6 for z in v['maxima'].values())
        q=d['methods']['quotient']
        assert 0<=d['stock_only']<=2*COUNT-q['verified']
        assert (0<=d['normalized_stock_verified']<=d['normalized_stock_calls']
                <=d['strict_witnesses'])
        if q['returned']!=q['verified']:
            failures.append(f+':false_accept')
        if f in FAMILIES[:4] and q['verified']<15:
            failures.append(f+':coverage')
    return failures


if __name__=='__main__':
    if not __debug__:
        raise RuntimeError('assertions required')
    result=json.loads(Path(sys.argv[1]).read_text())
    if len(sys.argv)>2:
        with Path(sys.argv[2]).open() as f:
            assert summarize([json.loads(s) for s in f])==result['cells']
    assert verdict(result['cells'])==result['failures']
    print('failures',result['failures'])
    for name,data in result['cells'].items():
        print(name,[data['methods'][m]['verified'] for m in METHODS],data['stock_only'])
