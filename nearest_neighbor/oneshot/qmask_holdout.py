#!/usr/bin/env python3
"""Independently verify slot order and replay recorded data. Never invoke a benchmark."""
from hashlib import sha256
from pathlib import Path
from statistics import median
import csv
import sys

HERE = Path(__file__).resolve().parent
LAWS = ["broad", "skew30", "wideMix", "slabPatch"] * 2 + ["offMix", "air", "ties", "late"]
TARGET = ("candidate", "bitmap")
METHODS = [TARGET] + [("fused", m) for m in ("plain-map", "partial", "tile1", "tile4", "across")]
BASE = ["window", "raw", "raw-pf", "raw512", "raw1024", "partial"]
METHODS += [("repeated", "AVX2:" + m) for m in BASE + ["pairs", "pairs-pf"]]
METHODS += [("repeated", "AVX512F+VL:" + m) for m in BASE + [
    "mask3-512", "min3-512", "stream8", "raw8x16", "raw8x64",
    "mask4-512", "mask4-1024", "min4-256", "min4-512", "min4-1024"]]
METHODS += [("kd", "kd" + str(i)) for i in (8, 16, 32, 64, 128, 256)]
METHODS += [("nonkd", m) for m in ("bvh32", "bvh64", "bvh128", "flat8", "facet8", "compact24")]
FAMILIES = ["fused", "repeated", "kd", "nonkd", "all"]
MASK = (1 << 64) - 1


def require(ok, reason):
    if not ok:
        raise SystemExit("Incomplete or invalid, unscored: " + reason)


def mt64(seed):
    # Independent MT19937-64 for the full Fisher-Yates sequence.
    a = [seed]
    for i in range(1, 312):
        v = a[-1]
        a.append((6364136223846793005 * (v ^ (v >> 62)) + i) & MASK)
    while True:
        for i in range(312):
            y = (a[i] & 0xffffffff80000000) | (a[(i + 1) % 312] & 0x7fffffff)
            a[i] = a[(i + 156) % 312] ^ (y >> 1) ^ (0xb5026f5aa96619e9 if y & 1 else 0)
        for v in a:
            v ^= (v >> 29) & 0x5555555555555555
            v ^= (v << 17) & 0x71d67fffeda60000
            v ^= (v << 37) & 0xfff7eee000000000
            yield v ^ (v >> 43)


def size(g):
    return 1310751 if 4 <= g <= 7 else 393251


def seed(g, t):
    return 10000019 + 131071*g + 1009*t


def plan():
    require(len(METHODS) == len(set(METHODS)) == 42, "declaration count")
    rng = mt64(11993111)
    for g, law in enumerate(LAWS):
        for t in range(7):
            ms = METHODS.copy()
            for k in range(len(ms), 1, -1):
                r = next(rng)
                while r < (1 << 64) % k:
                    r = next(rng)
                j = r % k
                ms[j], ms[k-1] = ms[k-1], ms[j]
            for slot, (kind, name) in enumerate(ms):
                yield f"{g} {law} {size(g)} {seed(g,t)} {t} {slot} {kind} {name}"


def order_bytes():
    return ("\n".join(plan()) + "\n").encode()


def digest(hits):
    h = 14695981039346656037
    for idx, d2 in hits:
        for b in idx.to_bytes(4, "little") + d2.to_bytes(8, "little"):
            h = ((h ^ b) * 1099511628211) & MASK
    return h


def manifest(folder, names):
    return "".join(sha256((folder / f).read_bytes()).hexdigest() + "  " + f + "\n" for f in names)


def div(x, y):
    return x // y if x >= 0 else -((-x) // y)


def prefix(g, t):
    # Independent Python implementation of the first two sites. The
    # pre-existing Data constructor consumes 48 random words for centers.
    law = LAWS[g]
    rng = mt64(seed(g, t))
    if law not in ("wideMix", "offMix", "slabPatch", "air"):
        for _ in range(48):
            next(rng)

    def u():
        return (next(rng) >> 34) - (1 << 29)

    def power():
        x = next(rng) >> 34
        x = (x * x) >> 30
        return ((x * x) >> 30) - (1 << 29)

    if law in ("wideMix", "offMix"):
        centers = [[div(3*u(), 4) for _ in range(3)] for i in range(16)]

    def site():
        if law == "broad":
            return [u(), u(), u()]
        if law == "skew30":
            return [power(), power(), power()]
        if law in ("wideMix", "offMix"):
            if next(rng) % 20 == 0:
                return [u(), u(), u()]
            i = next(rng) % 16
            return [c + div(sum(u() for _ in range(6)), 1 << (5+i%4)) for c in centers[i]]
        if law in ("slabPatch", "air"):
            x, y = u(), u()
            return [x, y, div(x+y, 4) + div(u(), 1024)]
        if law == "ties":
            a = 1 << 28 if next(rng) & 1 else -(1 << 28)
            v = [0, 0, 0]
            v[next(rng) % 3] = a
            return v
        require(law == "late", "unknown law")
        return [536870911]*3

    h = 14695981039346656037
    for x in site() + site():
        h = ((h ^ (x & 0xffffffff)) * 1099511628211) & MASK
    return h


def preflight(folder):
    source = (HERE / "qmask_once.cpp").read_text()
    runner = (HERE / "qmask_holdout.cpp").read_text()
    def body(s):
        return s[s.index("void require("):s.index("// Independent domain audit." if
                 "// Independent domain audit." in s else "void run(bool order_only)")]
    require(body(source) == body(runner), "method body changed")
    rows = read_csv(folder / "bounds.csv",
                    "g,t,seed,law,n,q,hash,x0,x1,y0,y1,z0,z1,qx0,qx1,qy0,qy1,qz0,qz1,prefix", 84)
    seen = set()
    for k, r in enumerate(rows):
        g, t = divmod(k, 7)
        require(r[:6] == list(map(str, [g, t, seed(g, t), LAWS[g], size(g), 16])), "fixture metadata")
        require(seed(g, t) > 10000000 and seed(g, t) not in seen, "not a fresh seed")
        seen.add(seed(g, t))
        require(int(r[19]) == prefix(g, t), "fixture prefix")
        require(0 <= int(r[6]) <= MASK, "hash value")
        for a, b in zip(r[7:19:2], r[8:19:2]):
            require(-(1 << 29) <= int(a) <= int(b) < (1 << 29), "bounds")
        if LAWS[g] in ("slabPatch", "air"):
            for i in (13, 15):
                require(int(r[i+1])-int(r[i]) < 1 << 24, "query patch bounds")


def verify_hashes(folder):
    raw = [f"g{g}.csv" for g in range(12)] + [
        "oracle.csv", "bounds.csv", "environment.txt", "started.txt", "finished.txt", "status.txt",
        "executable.sha256", "source.sha256"]
    require((folder / "evidence.sha256").read_text() == manifest(folder, raw), "changed raw evidence")
    require((folder / "status.txt").read_text() == "0\n", "nonzero status")
    require((folder / "source.sha256").read_bytes() == (HERE / "qmask-holdout.sha256").read_bytes(),
            "changed campaign freeze")
    sources = ["qmask-freeze.sha256", "qmask-campaign.sha256", "QMASK_HOLDOUT_GATE.md",
               "qmask_holdout.hpp", "qmask_holdout.cpp", "qmask_holdout.sh", "qmask_holdout.py"]
    require((folder / "source.sha256").read_text() == manifest(HERE, sources), "runner identity")
    meta = (folder / "executable.sha256").read_text().splitlines()
    require(len(meta) == 6 and [s[66:] for s in meta] ==
            ["qmask_holdout", "cross2.o", "cross512.o", "order.txt", "environment.txt", "bounds.csv"], "build manifest")
    require(meta[3][:64] == sha256(order_bytes()).hexdigest() and
            meta[5][:64] == sha256((folder / "bounds.csv").read_bytes()).hexdigest() and
            meta[4][:64] == sha256((folder / "environment.txt").read_bytes()).hexdigest(), "order/env hash")


def read_csv(path, cols, n):
    with path.open(newline="") as src:
        rows = list(csv.reader(src))
    require(len(rows) == n+1 and rows[0] == cols.split(",") and
            all(len(row) == len(rows[0]) for row in rows), "shape: " + path.name)
    return rows[1:]


def verify(folder):
    verify_hashes(folder)
    preflight(folder)
    oracle = read_csv(folder / "oracle.csv", "g,trial,seed,j,id,d2", 1344)
    expected = iter(plan())
    data = []
    for g in range(12):
        group = {m: [] for m in METHODS}
        cols = ("g,law,n,seed,trial,slot,family,method,build_ns,wall_ns,cpu_ns,okbits,hash,expected_hash"
                + "".join(f",id{j},d2_{j}" for j in range(16)))
        rows = read_csv(folder / f"g{g}.csv", cols, 294)
        for t in range(7):
            gold = []
            for j in range(16):
                a, b, c, i, idx, d2 = map(int, oracle[g*112+t*16+j])
                require((a, b, c, i) == (g, t, seed(g, t), j) and
                        0 <= idx < size(g) and 0 <= d2 < (1 << 62), "oracle record")
                if LAWS[g] == "ties":
                    require(idx == 0 and d2 == 1 << 56, "tie oracle")
                gold.append((idx, d2))
            value = digest(gold)
            for s in range(42):
                r = rows[t*42+s]
                require(" ".join(r[:8]) == next(expected), "slot, seed or method order")
                m = tuple(r[6:8])
                build, wall, cpu, bits, got, ref = map(int, r[8:14])
                require(0 <= build < wall and cpu > 0 and
                        (build > 0) == (m[0] in ("kd", "nonkd")), "bad timer")
                answers = list(zip(map(int, r[14::2]), map(int, r[15::2])))
                require(answers == gold and bits == 65535 and got == ref == value, "ID/distance mismatch")
                group[m].append((build, wall, cpu))
        require(all(len(v) == 7 for v in group.values()), "trial count")
        data.append(group)
    require(next(expected, None) is None, "incomplete method list")
    return data


def summarize(data):
    rows = ["g,law,n,family,method,median_build_ns,median_postbuild_ns,median_wall_ns,median_cpu_ns,"
            "wall_wins,wall_ties,cpu_wins,cpu_ties"]
    groups = ["g,law,n,metric,family,method,best_ns,bitmap_ns,ratio,strict_paired_wins"]
    head = ["# QMask: independent synthetic holdout", "",
            "3,528 calls; all 56,448 pairs of original ID and squared distance matched the exhaustive oracle. "
            "One CPU thread, seven fresh trials per group. All sixteen queries were available at entry. "
            "Times include checking and any construction; no saved index.", "",
            "Each ratio is the minimum control median divided by the fixed bitmap median; "
            "above one favors bitmap. A paired win requires beating all 41 on the same trial. "
            "Primary decisions use unrounded wall times. Groups 8–11 are hostile diagnostics, not scored."]
    passed, wins, stable = 0, 0, 0
    for metric, k in [("Wall", 1), ("Thread CPU", 2)]:
        head += ["", "## " + metric, "",
                 "| g | Law | N | Bitmap ns | Fused × | Repeated × | kd × | Non-kd × | Fastest control × | Wins / 7 |",
                 "|--:|:--|--:|--:|--:|--:|--:|--:|:--|--:|"]
        for g, by_method in enumerate(data):
            prefix = f"{g},{LAWS[g]},{size(g)}"
            def med(m, col):
                return median(x[col] for x in by_method[m])

            def beating(controls, col):
                return sum(all(by_method[TARGET][t][col] < by_method[c][t][col] for c in controls)
                           for t in range(7))

            def pairs(m, col):
                if m == TARGET:
                    return ","
                tied = sum(a[col] == b[col] for a, b in zip(by_method[TARGET], by_method[m]))
                return f"{beating([m], col)},{tied}"

            if k == 1:
                for m in METHODS:
                    post = median(wall-build for build, wall, cpu in by_method[m])
                    rows.append(f"{prefix},{m[0]},{m[1]},{med(m,0)},{post},{med(m,1)},{med(m,2)},"
                                f"{pairs(m,1)},{pairs(m,2)}")
            base = med(TARGET, k)
            cells = [str(g), LAWS[g], str(size(g)), str(base)]
            for family in FAMILIES:
                ms = [m for m in METHODS[1:] if family == "all" or m[0] == family]
                best = min(ms, key=lambda m: med(m,k))
                ns = med(best, k)
                nwin = beating(ms, k)
                groups.append(f"{prefix},{metric.lower().replace(' ', '_')},{family},{best[1]},"
                              f"{ns},{base},{ns/base:.9f},{nwin}")
                if family == "all":
                    cells += [f"{best[1]} {ns/base:.3f}", str(nwin)]
                    if k == 1 and g < 8:
                        passed += (4*ns >= 5*base and nwin >= 5)
                        stable += nwin >= 5
                        wins += ns > base
                else:
                    cells.append(f"{ns/base:.3f}")
            head.append("| " + " | ".join(cells) + " |")
    head += ["", f"**Gate: {'PASS' if passed == 8 else 'FAIL'}**. "
             f"{passed}/8 primary wall groups reached ≥1.25× AND ≥5/7 paired wins. "
             f"{stable}/8 reached ≥5/7; {wins}/8 strictly beat the fastest "
             "control median. This does not score a single query or establish a general speedup."]
    return {"medians.csv": rows, "groups.csv": groups, "summary.md": head}


def main():
    if len(sys.argv) == 3 and sys.argv[1] == "--preflight":
        folder = Path(sys.argv[2])
        preflight(folder)
        require((folder / "order.txt").read_bytes() == order_bytes(), "order preflight")
        print("Verified 3,528 slots, 84 fixture bounds/prefixes and unchanged method bodies. No search.")
        return
    require(len(sys.argv) == 2, "usage: python3 -B qmask_holdout.py OUTPUT")
    folder = Path(sys.argv[1])
    summaries = summarize(verify(folder))
    for name, lines in summaries.items():
        text = "\n".join(lines) + "\n"
        path = folder / name
        if path.exists():
            require(path.read_text() == text, "changed summary " + name)
        else:
            path.write_text(text)
    print("\n".join(summaries["summary.md"]))


if __name__ == "__main__":
    main()
