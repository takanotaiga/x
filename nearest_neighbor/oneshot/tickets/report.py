"""Validate an entire campaign; replay all 65 timings per paired trial."""
import argparse
import csv
import hashlib
import json
from collections import Counter, defaultdict
from pathlib import Path
from statistics import geometric_mean as gm, median
from run import jobs, laws, rounds, seeds, sizes

base = Path(__file__).resolve().parent
index = ("kd256", "compact24", "flat8")
common = ["raw", "raw-pf", "raw512", "raw1024", "partial"]
direct = (["AVX2/" + k for k in common + ["pairs", "pairs-pf"]]
          + ["AVX512F+VL/" + k for k in common + ["raw8x16", "raw8x64"]])
kernels = direct + ["AVX2/window", "AVX512F+VL/window", "AVX512F+VL/mask3-512",
                    "AVX512F+VL/min3-512", "AVX512F+VL/stream8", "AVX512BW+BMI2/dual16"]
methods = ["tickets", "halves", *index] + [
    f"{p}/{k}" for p in ("fixed", "claim", "serial") for k in kernels]
parallel_direct = [f"{p}/{k}" for p in ("fixed", "claim") for k in direct]
serial = [f"serial/{k}" for k in kernels]
columns = ("mode,n,law,seed,trial,slot,method,ns,cpu_ns,setup_ns,stop_ns,"
           "caller,worker,build_caller_ns,build_worker_ns,d2,id").split(",")


def require(ok):
    if not ok:
        raise ValueError("bad campaign record")


def pack(source, dest, values):
    wanted = {f"{m}-{n}-{s}.csv" for m, n, s in jobs(values)}
    require({p.name for p in source.glob("*.csv")} == wanted)
    packets = {"pool": [], "cold": []}
    for mode, n, seed in jobs(values):
        path = source / f"{mode}-{n}-{seed}.csv"
        with path.open(newline="") as stream:
            reader = csv.DictReader(stream)
            require(reader.fieldnames == columns)
            rows = list(reader)
        require(len(rows) == len(laws) * rounds * len(methods))
        for law in laws:
            pairs = defaultdict(dict)
            pool = set()
            for row in rows:
                require(row["law"] in laws and None not in row)
                if row["law"] != law:
                    continue
                data = {k: int(v) for k, v in row.items() if k not in ("law", "mode", "method")}
                name, rep = row["method"], data["trial"]
                require((row["mode"], data["n"], data["seed"]) == (mode, n, seed))
                require(name in methods and name not in pairs[rep] and rep in range(rounds))
                require(data["ns"] > 0 and data["cpu_ns"] >= 0)
                require(data["caller"] + data["worker"] == n and 0 <= data["caller"] <= n)
                if name in serial:
                    require(data["worker"] == 0)
                elif name == "halves" or name in index or name.startswith("fixed/"):
                    require(data["caller"] == n // 2)
                else:
                    require(data["caller"] % 16384 in (0, n % 16384))
                for key in ("build_caller_ns", "build_worker_ns"):
                    require(0 < data[key] <= data["ns"] if name in index else data[key] == 0)
                pool.add((data["setup_ns"], data["stop_ns"]))
                pairs[rep][name] = data
            require(len(pool) == 1)
            packet = {"n": n, "law": law, "seed": str(seed), "pool": pool.pop(),
                      "sha256_csv": hashlib.sha256(path.read_bytes()).hexdigest(), "queries": []}
            for j in range(rounds):
                trial = pairs[j]
                require(set(trial) == set(methods))
                require({v["slot"] for v in trial.values()} == set(range(len(methods))))
                answers = {(v["d2"], v["id"]) for v in trial.values()}
                require(len(answers) == 1)
                hit = answers.pop()
                builds = [[trial[k]["build_caller_ns"], trial[k]["build_worker_ns"]] for k in index]
                packet["queries"].append([*hit, trial["tickets"]["caller"], builds,
                                          [trial[name]["ns"] for name in methods]])
            packets[mode].append(packet)
    for mode, data in packets.items():
        with (dest / f"{mode}.json").open("x") as stream:
            stream.write('{"methods":' + json.dumps(methods) + ',"groups":[\n')
            stream.write(",\n".join(json.dumps(p, separators=(",", ":")) for p in data))
            stream.write("]}\n")


def read(dest, values):
    paired = {}
    for mode in ("cold", "pool"):
        result = json.loads((dest / f"{mode}.json").read_text())
        require(result["methods"] == methods)
        expected = [(n, law, str(s)) for m, n, s in jobs(values) if m == mode for law in laws]
        require([(g["n"], g["law"], g["seed"]) for g in result["groups"]] == expected)
        for group in result["groups"]:
            n, law, seed = group["n"], group["law"], group["seed"]
            pool = group["pool"]
            require(len(pool) == 2 and all(v > 0 if mode == "pool" else v == 0 for v in pool))
            times = defaultdict(list)
            caller, builds = [], defaultdict(list)
            wins = 0
            require(len(group["queries"]) == rounds)
            for i, (d, hit, owned, build, row) in enumerate(group["queries"]):
                require(0 <= d <= 3 * (2**30-1)**2 and 0 <= hit < n)
                require(paired.setdefault((n, law, seed, i), (d, hit)) == (d, hit))
                require(0 <= owned <= n and owned % 16384 in (0, n % 16384))
                require(len(row) == len(methods) and all(type(v) is int and v > 0 for v in row))
                require(len(build) == len(index))
                for name, t in zip(methods, row):
                    times[name].append(t)
                for name, pair in zip(index, build):
                    require(len(pair) == 2 and all(0 < b <= times[name][-1] for b in pair))
                    builds[name].append(pair)
                wins += row[0] < min(row[1:])
                caller.append(owned/n)
            med = {k: median(v) for k, v in times.items()}
            best = min(methods[1:], key=med.get)
            x = med["tickets"]
            yield dict(mode=mode, n=n, law=law, seed=seed, pool=pool, builds=builds, best=best,
                       all=med[best]/x, direct=min(med[k] for k in parallel_direct)/x,
                       serial=min(med[k] for k in serial)/x, index=min(med[k] for k in index)/x,
                       kd=med["kd256"]/x, halves=med["halves"]/x, elapsed=x/1000, wins=wins,
                       caller=caller)


def report(rows):
    print("mode N law tickets_us all direct2 serial index2 kd2 halves seedwins pairs caller%")
    passed = True
    for mode in ("cold", "pool"):
        group = [r for r in rows if r["mode"] == mode]
        for n in sizes:
            for law in laws:
                g = [r for r in group if r["n"] == n and r["law"] == law]
                ratios = [gm(r[k] for r in g) for k in ("all","direct","serial","index","kd","halves")]
                wins = sum(r["all"] > 1 for r in g)
                passed &= min(r["all"] for r in g) > 1 and ratios[0] >= 1.10
                print(mode, n, law, f"{median(r['elapsed'] for r in g):.2f}",
                      *(f"{v:.3f}" for v in ratios), wins, sum(r["wins"] for r in g),
                      f"{100*median(v for r in g for v in r['caller']):.1f}")
        print(mode, "winners:", Counter(r["best"] for r in group))
        for k in ("all","direct","serial","index","kd","halves"):
            v = [r[k] for r in group]
            print(mode, k, "wins", sum(x > 1 for x in v), "of", len(v),
                  f"range {min(v):.4f}..{max(v):.4f}; GM {gm(v):.4f}")
        print(mode, "median setup/stop us", *(median(r["pool"][i] for r in group)/1000 for i in range(2)))
        for n in sizes:
            for key in index:
                b = [p for r in group if r["n"] == n for p in r["builds"][key]]
                print(mode, n, key, "median build ms caller/worker",
                      *(round(median(t[i] for t in b)/1e6, 3) for i in range(2)))
    print("PASS" if passed else "REJECT", len(rows)*rounds*len(methods), "calls;",
          sum(r["wins"] for r in rows), "of", len(rows)*rounds, "paired strict wins")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("dest", nargs="?", type=Path, default=base)
    parser.add_argument("--from-csv", type=Path)
    args = parser.parse_args()
    values = seeds(base / "seeds.json")
    if args.from_csv:
        pack(args.from_csv, args.dest, values)
    report(list(read(args.dest, values)))
