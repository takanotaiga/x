"""Verify records, stimulus reproduction, measured byte arithmetic, gates and freezes.

This is a metadata audit. It neither acquires media nor decodes absent files.
"""
import hashlib
import json
import math
from pathlib import Path
import re
from screen import FAMILIES, FRAMES, HERE, scene, score
from transfer import METHODS, N, NAMES, summarize

ROOT=HERE.parents[2]


def load(file):
    return json.loads((HERE/file).read_text())


def pin(path,expected):
    assert hashlib.sha256(path.read_bytes()).hexdigest()==expected,path


def freeze(file,expected):
    path=HERE/file
    pin(path,expected)
    for line in path.read_text().splitlines():
        h,file=line.split('  ')
        pin(ROOT/file,h)


def audit(row,n,digest):
    assert re.fullmatch('[a-f0-9]{64}',digest)
    for key in ('best','fork',*(METHODS if 'name' in row else ())):
        record=row[key]
        size=record['bytes']
        assert isinstance(size,int) and size>0
        assert re.fullmatch('[a-f0-9]{64}',record['stream'])
        assert record['decodes']==[digest]*(2 if key=='fork' else 1)
        if key in ('best','fork','ffv1'):
            packets=record['packets']
            assert len(packets)==n and all(isinstance(p,int) and p>0 for p in packets)
            if key=='ffv1':
                assert size==sum(packets)+record['extradata'] and 0<record['extradata']<size<record['container']
            else:
                assert record['profile'] in ((241,) if key=='fork' else (1,2,4,7,10))
                assert size==16+8*n+sum(packets)
                assert min(packets)>=5


def report(rows,summary):
    def byte_count(row,k):
        return row[k]['bytes']
    for r in rows:
        print(r.get('name',r.get('family')),
              *(byte_count(r,k) for k in ('best','fork',*(METHODS if 'name' in r else ()))))
    ratios=[byte_count(r,'fork')/byte_count(r,'best') for r in rows]
    assert abs(math.prod(ratios)**(1/len(rows))-summary['geomean'])<1e-12
    assert abs(max(ratios)-summary['worst'])<1e-12
    assert abs(sum(byte_count(r,'best') for r in rows)*summary['sum_ratio']
               -sum(byte_count(r,'fork') for r in rows))<1e-7
    print(summary)


def main():
    freeze('freeze.sha256','0e905b406741f029edfea1c4f4cb42015506ec44bba20fda73cf4cf2c7304ec3')
    freeze('transfer-freeze.sha256','b3f3e0d7137b2c30aaefd9c2daa3cbdf811ad237efb18c6346b205e36a1f6c86')
    seeds=load('seeds.json')
    data=load('development.json')
    rows=data['results']
    assert [(r['seed'],r['family']) for r in rows]==[(s,f) for s in seeds for f in FAMILIES]
    for r in rows:
        digest=hashlib.sha256(scene(r['family'],int(r['seed']))).hexdigest()
        assert r['source']==digest
        audit(r,FRAMES,digest)
    assert score(rows)==data['summary'] and data['summary']['advance']
    report(rows,data['summary'])
    data=load('transfer.json')
    rows=data['results']
    assert [r['name'] for r in rows]==list(NAMES)
    sources=[{k:r[k] for k in ('name','sha256','fps','url')} for r in rows]
    assert hashlib.sha256((json.dumps(sources,indent=2)+'\n').encode()).hexdigest()==(
        '57961d8596d05814815ddfa358a6afef90b2db87349c07eae5fa8c8ba79b9e45')
    for r in rows:
        audit(r,N,r['sha256'])
    assert summarize(rows)==data['summary']
    report(rows,data['summary'])


if __name__=='__main__':
    if not __debug__: raise SystemExit('run without -O')
    main()
