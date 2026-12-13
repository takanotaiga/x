"""Recompute A3 using aggregate counts only, without any picture data."""
import argparse
import hashlib
import json
import math
from pathlib import Path

HERE = Path(__file__).resolve().parent
FROZEN = "ebb39cfcc9d444ee741e889692e4b86433c3e038ce70797dad754589976320f3"


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def need(condition, reason):
    if not condition:
        raise ValueError(reason)


def derive(path, full_bits):
    rows = {}
    for line in path.read_text().splitlines():
        x = line.split()
        need(len(x) == 13, "wrong row length")
        frame, tier, n, tiles, groups, nonempty, dc, retained_bins = map(int, x[:8])
        retained = float(x[8])
        bins, measured = int(x[9]), float(x[10])
        advance, delta = int(x[11]), float(x[12])
        need(frame in (8, 16, 24, 32) and tier == 0 and n in (8, 16, 32) and
             (frame, n) not in rows, "unexpected tier or transform")
        need(groups == tiles*(16 if n == 32 else 4) and 0 <= dc <= nonempty <= groups,
             "bad group counts")
        need(retained_bins >= groups+nonempty and bins >= nonempty and
             retained >= 0 and measured >= 0 and advance >= 0 and abs(delta) <= 8*nonempty,
             "invalid costs")
        need(abs(measured-8*advance-delta) < 1e-6, "bin-vs-span mismatch")
        rows[frame, n] = (tiles, groups, nonempty, dc, retained_bins, retained,
                          bins, 8*advance+delta)
    need(len(rows) == 12, "missing frame or transform")

    def subtotal(keys):
        counts = [sum(rows[k][i] for k in keys) for i in range(5)]
        tiles, groups, nonempty, dc, retained_bins = counts
        retained = math.fsum(rows[k][5] for k in keys)
        bins = sum(rows[k][6] for k in keys)
        ac = math.fsum(rows[k][7] for k in keys)
        return dict(tiles=tiles, groups=groups, nonempty=nonempty, dc_only=dc,
                    retained_bins=retained_bins, retained_bits=retained,
                    ac_bins=bins, ac_bits=ac, share_percent=100*ac/full_bits)

    total = subtotal(rows)
    by_frame = {str(t): subtotal([k for k in rows if k[0] == t]) for t in (8, 16, 24, 32)}
    by_dct = {str(n): subtotal([k for k in rows if k[1] == n]) for n in (8, 16, 32)}
    need(all(x["groups"] <= 3840*304//64 for x in by_frame.values()), "too many groups")
    need(0 < total["ac_bits"]+total["retained_bits"] < full_bits, "file budget")
    charges = dict(selector_bits=total["nonempty"], packet_bits=8*13*len(by_frame),
                   profile_bits=8*16)
    net = total["ac_bits"]-sum(charges.values())
    return dict(tier=0, complete_bits=full_bits, total=total, by_frame=by_frame,
                by_dct=by_dct, charges=charges, optimistic_credit_bits=net,
                optimistic_credit_percent=100*net/full_bits, gate_pass=net >= .15*full_bits)


def compare(row, expected):
    if isinstance(row, dict):
        need(row.keys() == expected.keys(), "unexpected fields")
        for key in row:
            compare(row[key], expected[key])
    elif isinstance(row, float):
        need(math.isclose(row, expected, rel_tol=1e-11, abs_tol=1e-7), "price mismatch")
    else:
        need(row == expected, "counter or decision mismatch")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("table", nargs="?", type=Path, default=HERE/"stats.txt")
    parser.add_argument("--print", action="store_true")
    options = parser.parse_args()
    run = json.loads((HERE/"run.json").read_text())
    protocol = json.loads((HERE/"protocol.json").read_text())
    need(digest(HERE/"protocol.json") == run["protocol"] == FROZEN, "protocol digest")
    need(run["display"] == protocol["decoded_sha256"], "recorded display digest")
    need(digest(HERE/"stats.txt") == run["stats"], "table digest")
    need(digest(HERE/"meter.patch") == run["patch"], "instrumentation digest")
    result = derive(options.table, 8*protocol["bytes"])
    if options.print:
        print(json.dumps(result, indent=2))
    else:
        compare(result, json.loads((HERE/"results.json").read_text()))
        print("A3: tier, counters, AC spans, charges and gate verified.")


if __name__ == "__main__":
    main()
