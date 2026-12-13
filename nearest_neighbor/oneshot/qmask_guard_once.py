#!/usr/bin/env python3
"""Independently verify slot order and replay recorded data. Never invoke a benchmark."""
from hashlib import sha256
from pathlib import Path
from statistics import median
import csv
import sys

HERE = Path(__file__).resolve().parent
LAWS = ["broad", "skew30", "wideMix", "slabPatch"] * 2 + ["ties", "late", "burst", "denseEnd"]
BITMAP = ("candidate", "bitmap")  # retain original runner label
CLEAN = ("standalone", "dense-safe")
TARGET = ("guard", "failover")
METHODS = [BITMAP] + [("fused", m) for m in ("plain-map", "partial", "tile1", "tile4", "across")]
BASE = ["window", "raw", "raw-pf", "raw512", "raw1024", "partial"]
METHODS += [("repeated", "AVX2:" + m) for m in BASE + ["pairs", "pairs-pf"]]
METHODS += [("repeated", "AVX512F+VL:" + m) for m in BASE + [
    "mask3-512", "min3-512", "stream8", "raw8x16", "raw8x64",
    "mask4-512", "mask4-1024", "min4-256", "min4-512", "min4-1024"]]
METHODS += [("kd", "kd" + str(i)) for i in (8, 16, 32, 64, 128, 256)]
METHODS += [("nonkd", m) for m in ("bvh32", "bvh64", "bvh128", "flat8", "facet8", "compact24")]
METHODS += [CLEAN, TARGET]
C42, C43 = METHODS[1:-1], METHODS[:-1]
FAMILIES = {k: [m for m in C42 if m[0] == k] for k in ("fused", "repeated", "kd", "nonkd")}
FAMILIES.update({"dense-safe": [CLEAN], "bitmap": [BITMAP], "other42": C42, "all43": C43})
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
    return 1048591 if 4 <= g <= 7 else 327683


def seed(g, t):
    return 30000023 + 262147*g + 2027*t


def plan():
    require(len(METHODS) == len(set(METHODS)) == 44 and len(C42) == 42 and len(C43) == 43, "declaration count")
    rng = mt64(34912037)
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
        if law in ("broad", "burst", "denseEnd"):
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
    source = (HERE / "qmask_holdout.cpp").read_text()
    runner = (HERE / "qmask_guard_once.cpp").read_text()
    added = '    direct("standalone","dense-safe",[&]{return guard::dense_safe(f.p,f.q);});\n    direct("guard","failover",[&]{return guard::failover(f.p,f.q);});\n'
    require(runner.count(added) == 1, "added declarations")
    runner = runner.replace(added, "")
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
        require(seed(g, t) > 30000000 and seed(g, t) not in seen, "not a fresh seed")
        seen.add(seed(g, t))
        require(int(r[19]) == prefix(g, t), "fixture prefix")
        require(0 <= int(r[6]) <= MASK, "hash value")
        for a, b in zip(r[7:19:2], r[8:19:2]):
            require(-(1 << 29) <= int(a) <= int(b) < (1 << 29), "bounds")
        if LAWS[g] in ("slabPatch", "air"):
            for i in (13, 15):
                require(int(r[i+1])-int(r[i]) < 1 << 24, "query patch bounds")

    work = read_csv(folder / "work.csv",
                    "g,t,n,admitted,screened,pairs,max_debt,trigger,transfer,grouped,tail,"
                    "guard_scalar,guard_vector,clean_scalar,clean_vector,qmask_exact,hash", 84)
    for i, r in enumerate(work):
        g, t, n, admitted, screened, pairs, peak, fire, hand, grouped, tail, gs, gv, cs, cv, qs, h = map(int, r)
        require((g, t) == divmod(i, 7) and n == admitted == size(g), "work dimensions")
        require(512 + screened + grouped + tail == n and grouped % 64 == 0 and 0 <= tail < 64,
                "admission partition")
        require(0 <= pairs <= screened+2048 and 0 <= peak <= 1280 and (peak > 1024) == (fire >= 0),
                "charge bound")
        require(gs <= cs+8192+screened+2048 and gv <= cv and 0 < gs+gv <= 16*n and
                0 < cs+cv <= 16*n and 0 < qs <= 16*n and 0 <= h <= MASK, "work cost")
        if hand >= 0:
            require(hand == screened+512 and 0 <= fire <= hand < n and
                    hand-fire <= 48 and hand % 64 == 32, "transfer")
        else:
            require(screened == n-512 and gs == qs and gv == 0, "no transfer")
    return work

def verify_hashes(folder):
    raw = [f"g{g}.csv" for g in range(12)] + [
        "oracle.csv", "bounds.csv", "work.csv", "environment.txt", "started.txt", "finished.txt", "status.txt",
        "executable.sha256", "source.sha256"]
    require((folder / "evidence.sha256").read_text() == manifest(folder, raw), "changed raw evidence")
    require((folder / "status.txt").read_text() == "0\n", "nonzero status")
    require((folder / "source.sha256").read_bytes() == (HERE / "qmask-guard-run.sha256").read_bytes(),
            "changed campaign freeze")
    sources = ["qmask-freeze.sha256", "qmask-campaign.sha256", "qmask-holdout.sha256",
               "qmask-guard.sha256", "qmask_guard_once.cpp", "qmask_guard_once.sh", "qmask_guard_once.py"]
    require((folder / "source.sha256").read_text() == manifest(HERE, sources), "runner identity")
    meta = (folder / "executable.sha256").read_text().splitlines()
    require(len(meta) == 7 and [s[66:] for s in meta] ==
            ["qmask_guard_once", "cross2.o", "cross512.o", "order.txt", "environment.txt", "bounds.csv", "work.csv"], "build manifest")
    require(meta[3][:64] == sha256(order_bytes()).hexdigest() and
            meta[6][:64] == sha256((folder / "work.csv").read_bytes()).hexdigest() and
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
    work = preflight(folder)
    oracle = read_csv(folder / "oracle.csv", "g,trial,seed,j,id,d2", 1344)
    expected = iter(plan())
    data = []
    for g in range(12):
        group = {m: [] for m in METHODS}
        cols = ("g,law,n,seed,trial,slot,family,method,build_ns,wall_ns,cpu_ns,okbits,hash,expected_hash"
                + "".join(f",id{j},d2_{j}" for j in range(16)))
        rows = read_csv(folder / f"g{g}.csv", cols, 308)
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
            require(value == int(work[g*7+t][-1]), "preflight oracle identity")
            for s in range(44):
                r = rows[t*44+s]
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


def score(guard, bitmap, other42, all43, nwins):
    # Integer nanoseconds only. A ratio shown rounded is never used.
    return (4*other42 >= 5*guard, nwins >= 5, 10*guard <= 11*bitmap,
            2*guard <= bitmap, guard <= 2*all43)


def summarize(data):
    rows = ["g,law,n,family,method,median_build_ns,median_postbuild_ns,median_wall_ns,median_cpu_ns,"
            "wall_ratio,wall_wins,wall_ties,cpu_ratio,cpu_wins,cpu_ties"]
    groups = ["g,law,n,metric,family,method,best_ns,guard_ns,ratio,strict_paired_wins"]
    verdicts = ["g,law,n,guard_ns,bitmap_ns,dense_safe_ns,best42_ns,best43_ns,guard_wins42,"
                "ratio_1_25,wins_5_of_7,overhead_1_10,at_most_half_bitmap,at_most_twice_best43,decision"]
    head = ["# QMask: one charged-failover campaign", "",
            "3,696 calls; all 59,136 (original ID, squared distance) pairs matched the exhaustive oracle. "
            "Seven trials per group. Sixteen known queries per call. All checks, map setup and index "
            "construction are charged. One host, CPU 0.", "",
            "Ratios are comparator median / failover median. Above 1 favors failover. "
            "Other42 includes dense-safe but excludes original bitmap. All43 includes both. "
            "Wins require beating every control in the specified set in the same trial. "
            "Primary groups 0–7 require three simultaneous conditions; groups 8–9 have two dense limits; "
            "groups 10–11 are diagnostics only."]
    primary, dense = 0, 0
    for metric, k in [("Wall", 1), ("Thread CPU", 2)]:
        head += ["", "## " + metric, "",
                 "| g | Law | N | Failover ns | Bitmap × | Dense-safe × | Other42 × | Wins / 7 | All43 × | Wins / 7 |",
                 "|--:|:--|--:|--:|--:|--:|:--|--:|:--|--:|"]
        for g, by_method in enumerate(data):
            prefix = f"{g},{LAWS[g]},{size(g)}"

            def med(m, col=k):
                return median(x[col] for x in by_method[m])

            def beating(controls, col=k):
                return sum(all(by_method[TARGET][t][col] < by_method[c][t][col] for c in controls)
                           for t in range(7))

            def pairs(m, col):
                if m == TARGET:
                    return ",,"
                tied = sum(a[col] == b[col] for a, b in zip(by_method[TARGET], by_method[m]))
                return f"{med(m,col)/med(TARGET,col):.9f},{beating([m], col)},{tied}"

            if k == 1:
                for m in METHODS:
                    post = median(wall-build for build, wall, cpu in by_method[m])
                    rows.append(f"{prefix},{m[0]},{m[1]},{med(m,0)},{post},{med(m,1)},{med(m,2)},"
                                f"{pairs(m,1)},{pairs(m,2)}")
            base, bitmap, clean = med(TARGET), med(BITMAP), med(CLEAN)
            cells = [str(g), LAWS[g], str(size(g)), str(base), f"{bitmap/base:.3f}", f"{clean/base:.3f}"]
            for family, ms in FAMILIES.items():
                best = min(ms, key=med)
                ns = med(best)
                nwin = beating(ms)
                groups.append(f"{prefix},{metric.lower().replace(' ', '_')},{family},{best[1]},"
                              f"{ns},{base},{ns/base:.9f},{nwin}")
                if family in ("other42", "all43"):
                    cells += [f"{best[1]} {ns/base:.3f}", str(nwin)]
            head.append("| " + " | ".join(cells) + " |")
            if k == 1:
                a, b, nwin = min(map(med, C42)), min(map(med, C43)), beating(C42)
                checks = score(base, bitmap, a, b, nwin)
                if g < 8:
                    passed = all(checks[:3])
                    primary += passed
                    flags = [str(int(x)) for x in checks[:3]] + ["", ""]
                elif g < 10:
                    passed = all(checks[3:])
                    dense += passed
                    flags = ["", "", ""] + [str(int(x)) for x in checks[3:]]
                else:
                    passed = None
                    flags = [""] * 5
                label = "diagnostic" if passed is None else ("pass" if passed else "fail")
                verdicts.append(f"{prefix},{base},{bitmap},{clean},{a},{b},{nwin}," +
                                ",".join(flags) + "," + label)
    head += ["", f"**Gate: {'PASS' if primary == 8 and dense == 2 else 'FAIL'}**. "
             f"{primary}/8 primary and {dense}/2 dense groups met all their requirements. "
             "See decisions.csv for the exact integer inputs. Not a single-query result."]
    return {"medians.csv": rows, "groups.csv": groups, "decisions.csv": verdicts, "summary.md": head}


def main():
    # Threshold equalities are included. One-nanosecond misses must fail.
    require(score(110, 100, 138, 100, 5)[:3] == (True, True, True) and
            score(111, 100, 138, 100, 4)[:3] == (False, False, False) and
            score(100, 200, 125, 50, 5) == (True, True, True, True, True) and
            score(101, 200, 125, 50, 5)[3:] == (False, False), "threshold boundary")
    if len(sys.argv) == 3 and sys.argv[1] == "--preflight":
        folder = Path(sys.argv[2])
        preflight(folder)
        require((folder / "order.txt").read_bytes() == order_bytes(), "order preflight")
        print("Verified 3,696 slots, 84 fixture bounds/prefixes and work, unchanged control bodies. No timing.")
        return
    require(len(sys.argv) == 2, "usage: python3 -B qmask_guard_once.py OUTPUT")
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
