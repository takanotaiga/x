"""Execute the frozen small cohort, or replay its local responses. No timers."""
import argparse
from collections import Counter
from fractions import Fraction as F
import json
from pathlib import Path
import resource
import subprocess

from exact import dyadic
from inventory import problems, screen

HERE = Path(__file__).resolve().parent
STOCK = "solved primal_infeasible dual_infeasible limit numerical profile_limit".split()
BOX = ("uncertified corner_exact stock_exact stock_bounded projected_exact "
       "projected_bounded separating_ray recession_ray").split()
REASON = ("verified no_cover invalid_witness infeasible_point above_budget "
          "inconclusive_solver limb_limit").split()
CURVE = ("certified no_curvature no_solution invalid_point infeasible_point "
         "above_budget arithmetic_limit").split()
METHODS = ("stock", "box", "face", "curvature")


def serialize(case):
    p, a, q, l, u, _, _ = case
    tokens = [str(len(q)), str(len(l))]
    for mat, lower in ((p, True), (a, False)):
        for i in range(mat.shape[0]):
            ix = [k for k in range(mat.indptr[i], mat.indptr[i+1])
                  if not lower or mat.indices[k] <= i]
            tokens.append(str(len(ix)))
            tokens.extend(str(mat.indices[k]) for k in ix)
            tokens.extend(repr(float(mat.data[k])) for k in ix)
    for v in (q, l, u):
        tokens.extend(repr(float(x)) for x in v)
    return " ".join(tokens)+"\n"


def evaluate(audit, values, rational=False):
    n, m = len(audit.q), len(audit.l)
    if len(values) != (n+m)*(3 if rational else 1):
        raise ValueError("wrong witness length")
    if rational:
        triples = zip(*[iter(map(int, values))]*3, strict=True)
        v = [F(a, b)*F(2)**e for a, b, e in triples]
    else:
        try:
            v = list(map(dyadic, values))
        except (ValueError, OverflowError):
            return dict(pass_all=False, failed=["nonfinite"])
    return audit.check(v[:n], v[n:])


def parse(raw, meta, audit):
    lines = [line.split() for line in raw.splitlines()]
    wanted = [k for k in METHODS if meta.get(k, True)]
    if [line[0] for line in lines] != wanted:
        raise ValueError("incomplete method responses")
    out = {}
    for key, *v in lines:
        rational = False
        if key == "stock":
            tag = STOCK[int(v.pop(0))]
            point = tag == "solved"
        if key == "box":
            tag = BOX[int(v.pop(0))]
            reason = REASON[int(v.pop(0))]
            point = tag in BOX[1:6]
            if tag == "uncertified":
                tag = reason
        if key == "face":
            attempts, rational = int(v.pop(0)), int(v.pop(0)) == 1
            if "audit" in out["box"]:
                if rational or attempts or v:
                    raise ValueError("rescue after successful prepass")
                out[key] = dict(status="box", attempts=0, audit=out["box"]["audit"])
                continue
            point = rational
            tag = "rescue" if point else ("unrecovered" if attempts else "not_attempted")
        if key == "curvature":
            tag = CURVE[int(v.pop(0))]
            point = tag == "certified"
        out[key] = dict(status=tag)
        if key == "face":
            out[key]["attempts"] = attempts
        if point:
            out[key]["audit"] = evaluate(audit, v, rational)
        elif v:
            raise ValueError("unexpected output on refusal")
    return out


def limit():
    size = 4*1024**3
    resource.setrlimit(resource.RLIMIT_AS, (size, size))


def measure(exe, data):
    try:
        proc = subprocess.run([exe], text=True, input=data, capture_output=True,
                              timeout=30, preexec_fn=limit, check=False)
    except subprocess.TimeoutExpired:
        return {"failure": "timeout"}
    if proc.returncode:
        return {"failure": "exit_"+str(proc.returncode)}
    return {"response": proc.stdout}


def results(source, exe, logs):
    population = [json.loads(line) for line in (HERE/"population.jsonl").read_text().splitlines()]
    if exe:
        logs.mkdir()
    for expect, (meta, case) in zip(population, problems(source), strict=True):
        record, audit = screen(meta, case)
        if record != expect:
            raise ValueError("input or admission drift: "+meta["name"])
        if audit is None:
            continue
        if not record["graph_gates"]:
            raise ValueError("frozen cohort has no Graph-start compatible instances")
        path = logs/(meta["name"]+".json")
        if exe:
            raw = measure(exe, serialize(case))
            path.write_text(json.dumps(raw))
        else:
            raw = json.loads(path.read_text())
        if "failure" in raw:
            out = {k: dict(status=raw["failure"]) for k in METHODS if record.get(k, True)}
        else:
            out = parse(raw["response"], record, audit)
        yield dict(name=meta["name"], methods=out)


def summarize(rows):
    for key in METHODS:
        methods = [r["methods"][key] for r in rows if key in r["methods"]]
        points = [z["audit"] for z in methods if "audit" in z]
        print(key, "eligible", len(methods), "proposals", len(points),
              dict(Counter(z["status"] for z in methods)))
        print({t: sum(p.get(t, False) for p in points)
               for t in ("numeric", "exact_feasible", "exact_kkt", "pass_all")})
        print("failed gates", dict(Counter(e for p in points for e in p["failed"])))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("source", type=Path)
    ap.add_argument("logs", type=Path)
    ap.add_argument("--exe", type=Path, help="omit to re-audit local logs only")
    ap.add_argument("--out", type=Path, help="omit to compare to committed results")
    args = ap.parse_args()
    rows = list(results(args.source, args.exe.resolve() if args.exe else None, args.logs))
    text = "".join(json.dumps(r, sort_keys=True, allow_nan=False)+"\n" for r in rows)
    if args.out:
        with args.out.open("x") as file:
            file.write(text)
    elif text != (HERE/"result.jsonl").read_text():
        raise ValueError("results differ from the recorded snapshot")
    summarize(rows)


if __name__ == "__main__":
    main()
