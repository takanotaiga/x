#!/usr/bin/env python3
"""Verify and summarize one existing JointRing campaign. Never run the executable."""
from pathlib import Path
from hashlib import sha256
import sys
from statistics import median

GROUPS = [(law, kind) for law in ("uniform", "quartic")
          for kind in ("inside", "corner", "front", "behind")]
METHODS = [("structured", m) for m in ("joint", "rings", "window", "planes", "dual")]
METHODS += [("trusted_full", m) for m in ("raw", "raw-pf")]
METHODS += [("checked", m) for m in ("joint", "rings", "raw-pf")]
for isa, extra in [("AVX2", ["pairs", "pairs-pf"]),
                   ("AVX512F+VL", ["mask3-512", "min3-512"])]:
    for name in ["window", "raw", "raw-pf", "raw512", "raw1024", "partial"] + extra:
        METHODS.append(("raw", isa + ":" + name))
METHODS += [("kd", "kd" + str(n)) for n in (8, 16, 32, 64, 128, 256)]
METHODS += [("nonkd", m) for m in ("bvh32", "bvh64", "bvh128", "flat8", "facet8")]
CANDIDATE = ("structured", "joint")
CHECKED = ("checked", "joint")
RINGS = ("structured", "rings")


def require(ok, reason):
    if not ok:
        raise SystemExit("Incomplete/unscored: " + reason)


def mt64(seed):
    # Cross-check C++ Fisher-Yates slots independently from the saved log.
    mask = (1 << 64) - 1
    a = [seed]
    for i in range(1, 312):
        v = a[-1]
        a.append((6364136223846793005 * (v ^ (v >> 62)) + i) & mask)
    while True:
        for i in range(312):
            y = (a[i] & 0xffffffff80000000) | (a[(i + 1) % 312] & 0x7fffffff)
            a[i] = a[(i + 156) % 312] ^ (y >> 1) ^ (0xb5026f5aa96619e9 if y & 1 else 0)
        for v in a:
            v ^= (v >> 29) & 0x5555555555555555
            v ^= (v << 17) & 0x71d67fffeda60000
            v ^= (v << 37) & 0xfff7eee000000000
            yield v ^ (v >> 43)


def order(rng):
    ms = METHODS.copy()
    for k in range(len(ms), 1, -1):
        r = next(rng)
        while r < (1 << 64) % k:
            r = next(rng)
        j = r % k
        ms[j], ms[k - 1] = ms[k - 1], ms[j]
    return ms


def check(folder):
    files = ["calls.txt", "environment.txt", "started.txt", "finished.txt", "status.txt",
             "executable.sha256", "source.sha256"]
    observed = "".join(sha256((folder / f).read_bytes()).hexdigest() + "  " + f + "\n" for f in files)
    require((folder / "evidence.sha256").read_text() == observed, "changed evidence")
    require((folder / "status.txt").read_text().strip() == "0", "nonzero process exit")
    require((folder / "source.sha256").read_bytes() ==
            Path(__file__).with_name("organized-freeze.sha256").read_bytes(), "changed freeze")
    text = (folder / "calls.txt").read_text().splitlines()
    require(len(METHODS) == 37 and len(text) == 2073, "wrong size")
    require(text[0] == "depth query trial slot kind method build_ns total_ns cpu_ns d2 id expected_d2 expected_id ok",
            "wrong columns")
    rng = mt64(2421479)
    rows = iter(text[1:])
    data = {}
    for group in GROUPS:
        data[group] = {m: [] for m in METHODS}
        for t in range(7):
            oracle = None
            for slot, m in enumerate(order(rng)):
                fields = next(rows).split()
                require(len(fields) == 14, "row length")
                require(tuple(fields[:2]) == group and tuple(map(int, fields[2:4])) == (t, slot)
                        and tuple(fields[4:6]) == m, "wrong group, slot or method")
                build, wall, cpu, d2, idx, expected, expected_id, ok = map(int, fields[6:])
                require(ok == 1 and d2 == expected and idx == expected_id and
                        0 <= idx < 76800 and 0 <= d2 < (1 << 62), "answer mismatch")
                if oracle is None:
                    oracle = (expected, expected_id)
                require(oracle == (expected, expected_id), "oracle changed across methods")
                require(0 <= build < wall and cpu > 0 and
                        (build > 0) == (m[0] in ("kd", "nonkd")), "inconsistent timer")
                data[group][m].append((build, wall, cpu))
    return data


def summarize(data):
    lines = ["depth query kind method median_build_ns median_search_ns median_wall_ns median_cpu_ns "
             "paired_candidate_wins paired_candidate_ties"]
    trusted = ["| Depth | Query | Joint ns | Best structured × | Rings × | Best trusted full × | Wins structured / full |",
               "|:--|:--|--:|:--|--:|:--|--:|"]
    checked = ["| Depth | Query | Checked joint ns | Checked rings × | Checked full × | Wins vs both |",
               "|:--|:--|--:|--:|--:|--:|"]
    context = ["| Depth | Query | Best raw ns | Best kd, build + first ns | Best non-kd, build + first ns |",
               "|:--|:--|:--|:--|:--|"]
    decisions = []
    for (law, kind), rows in data.items():
        def wall(m):
            return median(x[1] for x in rows[m])

        def group(g, exclude=None):
            return [m for m in METHODS if m[0] == g and m != exclude]

        def best(controls):
            return min(controls, key=wall)

        def wins(m, controls):
            return sum(all(rows[m][i][1] < rows[c][i][1] for c in controls) for i in range(7))

        def absolute(g):
            b = best(group(g))
            return f"{b[1]} {wall(b)}"

        for m in METHODS:
            r = rows[m]
            if m[0] in ("structured", "trusted_full", "checked"):
                ref = CHECKED if m[0] == "checked" else CANDIDATE
                pair = ("- -" if m == ref else
                        f"{wins(ref, [m])} {sum(a[1] == b[1] for a, b in zip(rows[ref], r))}")
            else:
                pair = "- -"
            lines.append(f"{law} {kind} {m[0]} {m[1]} {median(x[0] for x in r)} "
                         f"{median(x[1]-x[0] for x in r)} {wall(m)} {median(x[2] for x in r)} {pair}")
        alternatives = group("structured", CANDIDATE)
        direct = group("trusted_full")
        a, d = best(alternatives), best(direct)
        t = wall(CANDIDATE)
        trusted.append(f"| {law} | {kind} | {t} | {a[1]} {wall(a)/t:.3f} | {wall(RINGS)/t:.3f} | "
                       f"{d[1]} {wall(d)/t:.3f} | {wins(CANDIDATE, alternatives)} / {wins(CANDIDATE, direct)} |")
        r, s = group("checked", CHECKED)
        h = wall(CHECKED)
        checked.append(f"| {law} | {kind} | {h} | {wall(r)/h:.3f} | {wall(s)/h:.3f} | "
                       f"{wins(CHECKED, [r, s])} |")
        context.append(f"| {law} | {kind} | {absolute('raw')} | {absolute('kd')} | {absolute('nonkd')} |")
        ring_gate = (5*wall(RINGS) >= 6*t if kind == "corner" else 10*t <= 11*wall(RINGS))
        decisions.append((kind, wall(d) >= 2*t, ring_gate, t < wall(a)))
    original = all(x and y for _, x, y, z in decisions)
    strict = original and all(z for kind, x, y, z in decisions if kind == "corner")
    report = ["# JointRing: one synthetic pass", "",
              "2,072 exact checks passed. Seven trials per group. Ratios above 1 favor JointRing; "
              "a paired win requires beating every method in that comparison set.", "",
              "## Producer-guaranteed organized input", "", *trusted, "",
              "## Complete geometry audit per call", "", *checked, "",
              "## Arbitrary-order controls on these same dense rasters", "", *context, "",
              "Raw controls include coordinate validation, not projection checks. "
              "Neither the camera contract nor its timing applies to arbitrary layouts.", "",
              f"Original gate: {'pass' if original else 'fail'}. "
              f"Gate including reporting addendum: {'pass' if strict else 'fail'}. "
              f"Strict wins against all structured medians: {sum(x[3] for x in decisions)}/8."]
    return "\n".join(lines)+"\n", "\n".join(report)+"\n"


def main():
    require(len(sys.argv) == 2, "usage: python3 -B organized_report.py OUTPUT")
    folder = Path(sys.argv[1])
    data = check(folder)
    lines, report = summarize(data)
    for name, text in (("medians.txt", lines), ("summary.md", report)):
        path = folder / name
        if path.exists():
            require(path.read_text() == text, "changed summary: " + name)
        else:
            path.write_text(text)
    print(report, end="")


if __name__ == "__main__":
    main()
