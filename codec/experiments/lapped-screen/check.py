"""Check the frozen arithmetic accounting and matched-rate gate. No media needed."""
import argparse
import hashlib
import json
import math
from pathlib import Path

D = Path(__file__).resolve().parent
FROZEN = '338490189d8cea9707de148df0cb1fcc41bb8a6748e939ff0776a8f5e57f2b01'


def check(ok, reason):
    if not ok:
        raise ValueError(reason)


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def measure(table, rows, size):
    records = [line.split() for line in table.read_text().splitlines()]
    check(len(records) == rows and all(len(row) == size for row in records), table.name)
    return records


def limits(stats, size):
    tiles = {}
    payload = {}
    for row in measure(stats, 66, 8):
        t, scale, mode, n, bins, octets = map(int, row[:6])
        delta, exact = map(float, row[6:])
        expected = 22 if t % 2 else 17 if t % 4 else 14 if t % 8 else 11
        check(0 <= t < 33 and mode in (2, 3) and scale == expected, "frame metadata")
        check((t, mode) not in tiles and 0 <= n <= 4560, "tile count")
        check(bins >= 4*n and min(octets, exact) >= 0, "coefficient count")
        bits = 8*octets + delta
        check(abs(bits-exact) < 1e-5 and abs(delta) <= 8*n, "range and bin price disagree")
        tiles[t, mode] = n
        payload[t, mode] = bits

    def group(keys):
        total = math.fsum(payload[k] for k in keys)
        return dict(tiles=sum(tiles[k] for k in keys), bits=total, bytes_equivalent=total/8,
                    share_percent=100*total/(8*size))

    check(all(tiles[t, 2]+tiles[t, 3] <= 4560 for t in range(33)), "picture overlaps")
    by_mode = {str(m): group([k for k in tiles if k[1] == m]) for m in (2, 3)}
    by_role = {s: group([k for k in tiles if ("I" if k[0] == 0 else "B" if k[0] % 8 else "P") == s])
               for s in ("I", "P", "B")}
    entire = group(tiles)
    return tiles, dict(total=entire, by_mode=by_mode, by_picture_type=by_role,
                       gate1_pass=entire["share_percent"] >= 15)


def points(packets, tiles):
    trials = {}
    for row in measure(packets, 198, 11):
        t, q, option, n, size, sse, m2, m3 = map(int, row[:8])
        charge = float(row[8])
        check(0 <= t < 33 and q in (20, 24, 28) and option in (0, 1), "point metadata")
        check((q, option, t) not in trials, "duplicate packet")
        check(n == tiles[t, 2]+tiles[t, 3] and size >= 13 and 0 <= sse <= 255**2*256*n,
              "local sample count or packet size")
        check(0 <= m2 <= tiles[t, 2] and 0 <= m3 <= tiles[t, 3], "mode selection count")
        check(0 <= charge <= 8*size and (option or m2+m3+charge == 0), "flag cost")
        check(all(0 <= int(x) < 2**32 for x in row[9:]), "bad CRC32")
        trials[q, option, t] = size, sse, m2, m3, charge

    table = {}
    for option in (0, 1):
        values = []
        for q in (20, 24, 28):
            records = [trials[q, option, t] for t in range(33)]
            size, sse, m2, m3 = [sum(r[i] for r in records) for i in range(4)]
            psnr = 10*math.log10(255**2 * 256 * sum(tiles.values()) / sse)
            values.append(dict(q=q, bytes=size, squared_error=sse, psnr=psnr,
                               selected_from_mode2=m2, selected_from_mode3=m3,
                               selector_bits=math.fsum(r[4] for r in records)))
        table["with_lap" if option else "incumbent"] = values
    return table


def compare(table, fraction):
    curves = [[(r["psnr"], math.log(r["bytes"])) for r in rows[::-1]]
              for rows in table.values()]
    for curve in curves:
        check(all(x < a and y < b for (x, y), (a, b) in zip(curve, curve[1:])), "nonmonotone")
    lo = max(c[0][0] for c in curves)
    hi = min(c[-1][0] for c in curves)
    check(lo < hi, "no quality overlap")
    knots = sorted({lo, hi} | {x for c in curves for x, y in c if lo < x < hi})

    def price(curve, p):
        for (a, b), (c, d) in zip(curve, curve[1:]):
            if a <= p <= c:
                return b + (p-a)*(d-b)/(c-a)
        raise ValueError("extrapolation")

    def difference(p):
        return price(curves[1], p) - price(curves[0], p)

    area = math.fsum((b-a)*(difference(a)+difference(b))/2
                     for a, b in zip(knots, knots[1:]))
    change = math.expm1(area/(hi-lo))
    return dict(common_psnr=[lo, hi], local_rate_change_percent=100*change,
                projected_change_percent=100*change*fraction,
                gate2_pass=(change <= -0.20 and fraction*change <= -0.03))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--stats", type=Path, default=D / "stats.txt")
    parser.add_argument("--packets", type=Path, default=D / "packets.txt")
    parser.add_argument("--print", action="store_true")
    args = parser.parse_args()
    protocol = json.loads((D/"protocol.json").read_text())
    run = json.loads((D/"run.json").read_text())
    check(run["protocol"] == FROZEN == digest(D/"protocol.json"), "protocol")
    for path, h in (("meter.patch", run["patch"]), ("lap.h", run["tests"]["lap"]),
                    ("test_lap.cpp", run["tests"]["test"]), ("local.cpp", run["local"]["cpp"]),
                    ("stats.txt", run["stats"]), ("packets.txt", run["local"]["packets"])):
        check(digest(D/path) == h, path + " hash")
    check(run["display"] == protocol["decoded_sha256"] and
          run["local"]["raw"] == protocol["raw_sha256"], "sample identity")
    tiles, first = limits(args.stats, protocol["bytes"])
    check(first["gate1_pass"], "ineligible for local study")
    table = points(args.packets, tiles)
    result = dict(eligibility=first, local=table,
                  comparison=compare(table, first["total"]["share_percent"]/100))
    if args.print:
        print(json.dumps(result, indent=2))
        return
    saved = json.loads((D/"results.json").read_text())

    def verify(a, b):
        if isinstance(a, dict):
            check(a.keys() == b.keys(), "unexpected fields")
            for k in a:
                verify(a[k], b[k])
        elif isinstance(a, list):
            check(len(a) == len(b), "inconsistent rows")
            for x, y in zip(a, b):
                verify(x, y)
        elif isinstance(a, float):
            check(math.isclose(a, b, rel_tol=1e-11, abs_tol=1e-8), "computed rate mismatch")
        else:
            check(a == b, "count or decision mismatch")

    verify(result, saved)
    print("L1 arithmetic, 198 local packet counters and both decisions match.")


if __name__ == "__main__":
    main()
