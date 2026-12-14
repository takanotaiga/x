"""Offline checks; with local records, reconstruct the complete aggregate."""
from collections import Counter
import json
from pathlib import Path
import sys

COUNTS=dict(original=96,pairs=16,chain=16,long=12,branch=12,linked_tree=12,
            mixed=12,boundary=12)
TARGETS=dict(chain=15,long=11,branch=11,linked_tree=11)
METRICS=('primal','normal','complement','stationarity','width')
WORK=('initial_sweeps','graph_trials','relax_sweeps','arc_tests','retry_sweeps',
      'initial_stock','retry_stock')


def summarize(entries):
    assert Counter(r['name'] for r in entries)==COUNTS
    cells={}
    for name in COUNTS:
        rows=[r for r in entries if r['name']==name]
        for r in rows:
            assert r['arc_tests']==2*r['m']*r['relax_sweeps']
            if r['route']!='unchanged':
                assert r['base']=='phase' and r['initial_sweeps']==128
            if r['route']=='recovered':
                assert r['graph_witness'] and r['retry']=='ok' and r['max_extra']<=1.e-12
            if r['gate']=='ok':
                assert r['returned'] and set(r['metrics'])==set(METRICS)
        good=[r for r in rows if r['gate']=='ok']
        cells[name]=dict(
            n_histogram=dict(Counter(str(r['n']) for r in rows)),
            base=dict(Counter(r['base'] for r in rows)),
            routes=dict(Counter(r['route'] for r in rows)),
            retry=dict(Counter(r['retry'] for r in rows)),
            graph_certified=sum(r['graph_witness'] for r in rows),
            reserved=dict(Counter(str(r['reserve_shift']) for r in rows if r['graph_witness'])),
            returned=sum(r['returned'] for r in rows),verified=len(good),
            raw_zero_verified=sum(r['max_extra']==0. for r in good),
            lost=sum(r['base']=='ok' and r['gate']!='ok' for r in rows),
            gate=dict(Counter(r['gate'] for r in rows)),
            max_incoming_dual=max(r['max_extra'] for r in rows),
            largest={k:max((r['metrics'][k] for r in good),default=None) for k in METRICS},
            work={k:sum(r[k] for r in rows) for k in WORK})
    return cells


def verdict(cells):
    assert set(cells)==set(COUNTS)
    bad=[]
    raw=[]
    for name,c in cells.items():
        n=COUNTS[name]
        for k in ('n_histogram','base','routes','retry','gate'):
            assert sum(c[k].values())==n
        if name in ('original','pairs','chain'):
            assert c['base'].get('ok',0)==dict(original=78,pairs=16,chain=0)[name]
        else:
            assert c['n_histogram']=={'32':6,'64':6}
        assert c['verified']==c['gate'].get('ok',0)
        assert 0<=c['raw_zero_verified']<=c['verified']<=c['returned']<=n
        assert sum(c['reserved'].values())==c['graph_certified']
        assert c['graph_certified']>=c['routes'].get('recovered',0)
        assert set(c['work'])==set(WORK) and min(c['work'].values())>=0
        if c['verified']:
            assert all(0<=v<=1.e-6 for v in c['largest'].values())
        if c['lost'] or c['returned']!=c['verified']:
            bad.append(name+':quality')
        if name=='boundary' and (c['returned'] or c['graph_certified']):
            bad.append(name+':boundary')
        if c['verified']<TARGETS.get(name,0):
            bad.append(name+':coverage')
        if c['raw_zero_verified']<TARGETS.get(name,0):
            raw.append(name+':coverage')
    return dict(raw_zero=raw,transfer=bad)


if __name__=='__main__':
    if not __debug__:
        raise RuntimeError('assertions required')
    result=json.loads(Path(sys.argv[1]).read_text())
    if len(sys.argv)>2:
        with Path(sys.argv[2]).open() as f:
            assert summarize([json.loads(s) for s in f])==result['cells']
    assert verdict(result['cells'])==result['failures']
    print('failed gates',result['failures'])
    for name,c in result['cells'].items():
        print(name,c['base'].get('ok',0),c['graph_certified'],c['raw_zero_verified'],c['verified'])
