"""Exact audit of all original KKT witnesses; no raw solutions in published data."""
import argparse
from collections import Counter
from fractions import Fraction as F
from hashlib import sha256
import json
from math import inf, lcm
from pathlib import Path
from random import Random
import sys

import numpy as np
from scipy.sparse import csr_matrix

HERE = Path(__file__).resolve().parent
COVERAGE = HERE.parent/"public-coverage"
sys.path[:0] = [str(COVERAGE), str(HERE.parent/"certified-face")]
from audit import fresh_cases
from exact import Audit
from inventory import problems, screen
from run import measure, serialize, STOCK

if not __debug__:
    raise SystemExit("do not disable validation")

COUNTS = ("sets", "images", "bad_pivots", "swaps", "checked", "oversized",
          "singular", "wrong_face", "capped", "overflow", "winning_mode")
OLD = 0x178a240e805f96dd


def arrays(p, a, q, l, u):
    n = len(q)
    matrix = csr_matrix(np.array(a, dtype=float).reshape(-1, n))
    return (csr_matrix(np.array(p, dtype=float)), matrix, np.array(q, dtype=float),
            np.array(l, dtype=float), np.array(u, dtype=float), 0., F())


def generated(rng, kind, n):
    # Integer Gram products small enough to be exact binary64.
    b = np.array([[rng.randint(-256, 256) for _ in range(n)] for _ in range(n)])
    p = (b@b.T)/65536 + n*np.eye(n)
    q = [n*rng.randint(-64, 64)/32 for _ in range(n)]
    a, l, u = [], [], []
    if kind in ("equality", "dependent"):
        k = n//4
        for j in range(k):
            row = [0.]*n
            row[j] = 1.
            for v in rng.sample(range(k, n), 4):
                row[v] = rng.choice((-7, -3, -1, 1, 3, 7))/8
            a.append(row)
            l.append(rng.randint(-64, 64)/32)
        if kind == "dependent":
            a.append([v*2 for v in a[0]])
            l.append(2*l[0])
        u = list(l)
    elif kind == "mixed":
        for j in range(n):
            a.append([int(v == j) for v in range(n)])
            l.append(-rng.randint(3, 12)/16)
            u.append(rng.randint(3, 12)/16)
        for j in range(n//2):
            row = [0.]*n
            for v in rng.sample(range(n), 3):
                row[v] = rng.choice((-5, -3, -1, 1, 3, 5))/4
            a.append(row)
            bnd = rng.randint(1, 8)/16
            l.append(-inf if j%2 else -bnd)
            u.append(bnd if j%2 else inf)
    else:
        assert kind == "dense"
    return arrays(p, a, q, l, u)


def cases(source, seed):
    population = [json.loads(row) for row in (COVERAGE/"population.jsonl").read_text().splitlines()]
    old = [json.loads(row) for row in (COVERAGE/"result.jsonl").read_text().splitlines()]
    outcomes = {d["name"]: any(m.get("audit", {}).get("pass_all")
                               for m in d["methods"].values()) for d in old}
    assert len(outcomes) == 26 and sum(outcomes.values()) == 14
    for expected, (meta, case) in zip(population, problems(source), strict=True):
        record, audit = screen(meta, case)
        assert record == expected
        if audit is not None:
            key = meta["name"]
            family = "public_prior_pass" if outcomes.pop(key) else "public_unresolved"
            yield family, key, case, audit
    assert not outcomes
    i = 0
    for family, values, *_ in fresh_cases(OLD):
        if family == "free_large":
            case = arrays(*values[:5])
            yield "prior_large", f"large-{i:02}", case, Audit(case)
            i += 1
    assert i == 24
    rng = Random(seed)
    for family in ("dense", "equality", "mixed", "dependent"):
        for n in (12, 24, 36, 48):
            for j in range(2 if family == "dependent" else 4):
                case = generated(rng, family, n)
                yield family, f"{family}-{n}-{j}", case, Audit(case)


def audit_response(raw, audit):
    if "failure" in raw:
        return dict(exact=False, failure=raw["failure"])
    values = raw["response"].split()
    if len(values) < 12:
        raise ValueError("short response")
    status = int(values[0])
    assert 0 <= status < len(STOCK)
    trace = dict(zip(COUNTS, map(int, values[1:12]), strict=True))
    mode = trace["winning_mode"]
    assert -1 <= mode < 4 and 0 <= trace["sets"] <= 4
    assert 0 <= trace["images"] <= 216*trace["sets"]
    assert trace["sets"] == sum(trace[t] for t in
        ("oversized", "singular", "wrong_face", "capped", "overflow"))+int(mode >= 0)
    if mode == -1:
        assert len(values) == 12
        return dict(exact=False, stock=STOCK[status], trace=trace)
    n, m = len(audit.q), len(audit.a)
    assert len(values) == 13+n+m and status == 0
    denominator = int(values[12], 16)
    assert 0 < denominator < (1 << (30*216))
    nums = [int(v, 16) for v in values[13:]]
    assert max(abs(v) for v in nums) < (1 << (30*216))
    xy = [F(v, denominator) for v in nums]
    checked = audit.check(xy[:n], xy[n:])
    assert checked["exact_kkt"] and checked["pass_all"] and checked["width"] == 0.
    return dict(exact=True, stock=STOCK[status], trace=trace, bits=denominator.bit_length(),
                reduced_bits=lcm(*(v.denominator for v in xy)).bit_length())


def report(args):
    if args.exe:
        args.logs.mkdir()
    rows = []
    for family, name, case, audit in cases(args.source, args.seed):
        assert audit.psd.valid
        stream = serialize(case)
        path = args.logs/(name+".json")
        if args.exe:
            raw = measure(args.exe.resolve(), stream)
            path.write_text(json.dumps(raw))
        else:
            raw = json.loads(path.read_text())
        row = dict(family=family, name=name, n=len(audit.q), m=len(audit.a),
                   input=sha256(stream.encode()).hexdigest(), **audit_response(raw, audit))
        rows.append(row)
    counts = Counter(r["family"] for r in rows)
    assert counts == dict(public_prior_pass=14, public_unresolved=12, prior_large=24,
                          dense=16, equality=16, mixed=16, dependent=8)
    passed = Counter(r["family"] for r in rows if r["exact"])
    gate = (passed["public_unresolved"] >= 2 and passed["prior_large"] == 24 and
            passed["dense"] >= 15 and passed["equality"] >= 15 and
            passed["mixed"] >= 8 and passed["dependent"] == 0)
    for family, total in counts.items():
        group = [r for r in rows if r["family"] == family]
        print(family, passed[family], "/", total,
              "images", sum(r.get("trace", {}).get("images", 0) for r in group),
              "max reduced bits", max(r.get("reduced_bits", 0) for r in group))
    print("gate", gate)
    return dict(seed=hex(args.seed), gate=gate, records=rows)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("source", type=Path)
    parser.add_argument("logs", type=Path)
    parser.add_argument("--seed", type=lambda s: int(s, 0), required=True)
    parser.add_argument("--exe", type=Path)
    parser.add_argument("--out", type=Path)
    args = parser.parse_args()
    r = report(args)
    records = ",\n".join("    "+json.dumps(v, sort_keys=True) for v in r.pop("records"))
    text = json.dumps(r, sort_keys=True)[:-1]+', "records": [\n'+records+'\n]}\n'
    if args.out:
        with args.out.open("x") as file:
            file.write(text)
    elif text != (HERE/"result.json").read_text():
        raise ValueError("different results")


if __name__ == "__main__":
    main()
