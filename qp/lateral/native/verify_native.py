"""Check compact evidence or independently reduce native_replay.py's private logs."""
import argparse
from collections import Counter, defaultdict
import csv
from hashlib import sha256
from itertools import product
import json
from math import isfinite, ceil
from pathlib import Path
from statistics import median

BASE = Path(__file__).resolve().parent
DENSE = ('xqp','osqp5','osqp25','osqp1p','osqp5p','osqp10p','osqp25p',
         'prox_dense','hp_dense_s9','hp_dense_s12','hp_dense_b12')
OCP = ('hp_ocp_s9','hp_ocp_s12','hp_ocp_b12')
MODES = ('fresh','reset','reuse')
CASES = ('arc','sweep','switch')
METRICS = ('primal','normal','complement','stationarity','width')


def key(r):
    return tuple(r[k] for k in ('scope','case','mode','method'))


def check(condition, detail):
    if not condition:
        raise ValueError(str(detail))


def table(p, count):
    with p.open() as f:
        rows = list(csv.DictReader(f))
    result = {key(r):r for r in rows}
    check(len(result)==len(rows), 'duplicate rows')
    for k, r in result.items():
        check(int(r['calls'])==count, k)
        failures = sum(int(pair.split(':')[1]) for pair in r['failures'].split(';') if pair)
        check(int(r['verified'])+failures==count, k)
        if count==120:
            check(0<=int(r['paired_first_commands'])<=int(r['verified']), k)
            for part in ('wall','prepare','solve','subsequent'):
                check(0<float(r[part+'_p50_us'])<=float(r[part+'_p95_us'])<float('inf'), k)
        if not failures:
            check(all(0<=float(r['max_'+m])<=1.e-6 for m in METRICS), k)
    return result


def reduce_logs(path, rows, timed):
    packets = defaultdict(dict)
    with path.open() as f:
        for line in f:
            r = json.loads(line)
            k, i = key(r), (r['repeat'], r['frame'])
            check(i not in packets[k], (k,i,'repeat'))
            packets[k][i] = r
            if r['status']:
                check(r['gate']==f"status_{r['status']}", (k,i,'status'))
            elif r['gate']!='invalid':
                check(all(isfinite(r[m]) and r[m]>=0 for m in METRICS), (k,i,'metric'))
                # Gate decisions in the solver replay are exact fractions.
                # At a rounded threshold equality the textual gate is authoritative.
                for m in METRICS:
                    check(r[m]==1.e-6 or (r[m]>1.e-6)==(m in r['gate'].split('+')), (k,i,m))
                check(r['gate']=='ok' or set(r['gate'].split('+'))<=set(METRICS), (k,i,'gate'))
    check(set(packets)==set(rows), 'log inventory')
    for k, packet in packets.items():
        check(set(packet)==set(product(range(1,4 if timed else 2), range(40))), (k,'frame inventory'))
        r = rows[k]
        freq = Counter(a['gate'] for a in packet.values())
        check(freq.pop('ok', 0)==int(r['verified']), (k,'verified'))
        check(';'.join(f'{a}:{b}' for a,b in sorted(freq.items()))==r['failures'], (k,'failures'))
        for m in METRICS:
            v = [a[m] for a in packet.values() if m in a]
            check((f'{max(v):.8g}' if v else '')==r['max_'+m], (k,m))
        if not timed:
            continue
        durations = defaultdict(list)
        reference = packets['dense',k[1],'fresh','xqp']
        diffs = []
        for (_, i), a in packet.items():
            p, s = a['prepare_ns'], a['solve_ns']
            check(min(p,s)>0, (k,'duration'))
            for kind, value in [('prepare',p),('solve',s),('wall',p+s),
                                ('subsequent' if i else 'first',p+s)]:
                durations[kind].append(value)
            ref = reference[1, i]
            if a['gate']==ref['gate']=='ok':
                diffs.append(abs(a['first']-ref['first']))
        check(len(diffs)==int(r['paired_first_commands']), (k,'first count'))
        check((f'{max(diffs):.8g}' if diffs else '')==r['max_first_difference'], (k,'first diff'))
        for part, values in durations.items():
            check(median(values)/1000==float(r[part+'_p50_us']), (k,part,'median'))
            if part!='first':
                p95 = sorted(values)[ceil(.95*len(values))-1]/1000
                check(p95==float(r[part+'_p95_us']), (k,part,'p95'))
    print(path.name, sum(len(a) for a in packets.values()), 'records checked')


def main(folder, logs):
    for line in (BASE/'native.freeze').read_text().splitlines():
        digest, name = line.split()
        check(sha256((BASE/name).read_bytes()).hexdigest()==digest, name)
    pre = table(folder/'preflight.csv', 40)
    rows = table(folder/'native.csv', 120)
    meta = json.loads((folder/'native.json').read_text())
    check(meta['inputs']==json.loads((BASE.parent/'replay.json').read_text())['inputs'], 'fixture hash')
    check(set(pre)==set(product(['horizon'],CASES,MODES,OCP)), 'stage preflight')
    eligible_stage = {k for k,r in pre.items() if int(r['verified'])==40}
    check(set(rows)==set(product(['dense','horizon'],CASES,MODES,DENSE))|eligible_stage, 'timed rows')
    check(len(rows)*120==meta['measured_calls'] and len(pre)*40==meta['preflight_calls'], 'call totals')
    check(.85<=meta['idle_before']<=1 and 0<meta['address_space_bytes']<=4*1024**3, 'resource guards')
    if logs:
        reduce_logs(logs/'preflight.jsonl',pre,False)
        reduce_logs(logs/'measured.jsonl',rows,True)
    print('passed checks:',sum(int(r['verified']) for r in rows.values()),'/',len(rows)*120)
    for scope, mode, case in product(['dense','horizon'],MODES,CASES):
        cell = {m:r for (s,c,h,m),r in rows.items() if (s,c,h)==(scope,case,mode)}
        def fastest(q, verified=True, prefix=''):
            candidates = [m for m,r in cell.items() if m!='xqp' and m.startswith(prefix)
                          and (not verified or int(r['verified'])==120)]
            return min(candidates, key=lambda m:float(cell[m][q]), default='-')
        median_key, tail_key = 'wall_p50_us','wall_p95_us'
        a, t = fastest(median_key), fastest(tail_key)
        ratio = '-'
        if a!='-' and int(cell['xqp']['verified'])==120:
            ratio = format(float(cell[a][median_key])/float(cell['xqp'][median_key]),'.3f')
        print(scope,mode,case,'median:',a,'ratio:',ratio,'tail:',t,
              'raw:',fastest(median_key,False),'OSQP:',fastest(median_key,prefix='osqp'),
              'HP dense:',fastest(median_key,prefix='hp_dense'),'HP stage:',fastest(median_key,prefix='hp_ocp'))


if __name__=='__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--evidence', type=Path, default=BASE)
    parser.add_argument('--logs', type=Path, help='local directory containing both private JSONL files')
    args = parser.parse_args()
    main(args.evidence, args.logs)
