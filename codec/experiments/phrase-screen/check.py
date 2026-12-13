"""Verify D1 aggregate costs without reading the test video."""
import argparse
import hashlib
import json
import math
from pathlib import Path

HERE = Path(__file__).resolve().parent
PROTOCOL = '4ad509f429a2e5914566d7c2e299ebadac7eb81883cc1a606f0fc65c4b1d4351'


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def need(ok, message):
    if not ok:
        raise ValueError(message)


def near(a, b):
    return math.isclose(a, b, rel_tol=1e-10, abs_tol=1e-7)


def kt(counts):
    """Joint KT price from counts, independently of the observed ordering."""
    half = len(counts)/2
    norm = math.lgamma(half + sum(counts)) - math.lgamma(half)
    data = math.fsum(math.lgamma(n+.5) - math.lgamma(.5) for n in counts)
    return (norm-data)/math.log(2)


def compute(path, size):
    bases = {b + 800*i for b, n in ((200, 4), (6200, 8), (15000, 8)) for i in range(n)}
    group_count = hits = literals = bins = omitted_bins = suffix = 0
    rank_hist = [0]*13
    # Each row is one persistent (base, layer) context.
    entries = {}
    for line in path.read_text().splitlines():
        cols = line.split()
        need(len(cols) == 27, "wrong row length")
        base, layer, n, h, l, decisions, removed = map(int, cols[:7])
        presence, credit, retained, hit, literal, classes = map(float, cols[7:13])
        raw = int(cols[13])
        hist = list(map(int, cols[14:]))
        need(base in bases and layer in range(4) and (base, layer) not in entries,
             "bad context")
        need(n > 0 and min(h, l, *hist) >= 0 and n >= h+l and sum(hist) == h, "counts")
        need(decisions >= n+h+l and h <= removed <= decisions-n-l, "syntax bins")
        need(all(math.isfinite(x) and x >= 0 for x in
                 (presence, credit, retained, hit, literal, classes)), "bad price")
        need(near(hit+literal, kt([h, l])), "flag KT mismatch")
        need(near(classes, kt(hist)), "rank KT mismatch")
        need(raw == sum(k*value for k, value in enumerate(hist)), "rank suffix mismatch")
        entries[base, layer] = (presence, credit, retained, hit, literal, classes)
        group_count += n
        hits += h
        literals += l
        bins += decisions
        omitted_bins += removed
        suffix += raw
        rank_hist = [a+b for a, b in zip(rank_hist, hist)]

    presence, credit, retained, hit, literal, classes = [
        math.fsum(r[i] for r in entries.values()) for i in range(6)]
    all_bits = 8*size
    need(0 < presence+credit+retained < all_bits, "impossible file budget")
    need(hits and literals, "no observations")
    # Presence and literal payloads were already in the old file.
    # Do not charge either one twice. The literal FLAG is additional.
    charge = hit+literal+classes+suffix+128
    delta = charge-credit
    return dict(
        contexts=len(entries), groups=group_count, nonempty=hits+literals,
        dictionary_hits=hits, literals=literals, hit_percent=100*hits/(hits+literals),
        checked_syntax_bins=bins, hit_post_presence_bins=omitted_bins,
        rank_histogram=rank_hist,
        original_bits=dict(presence=presence, hit_post_presence=credit,
                           literal_post_presence=retained,
                           other=all_bits-presence-credit-retained),
        estimated_charges_bits=dict(hit_flags=hit, literal_flags=literal,
                                   rank_classes=classes, rank_suffixes=suffix,
                                   profile=128, total=charge),
        bits_per_hit=dict(omitted=credit/hits,
                          class_and_suffix=(classes+suffix)/hits,
                          all_charges_including_literal_flags=charge/hits),
        free_omission_change_percent=-100*credit/all_bits,
        estimated_change_bytes=delta/8,
        estimated_change_percent=100*delta/all_bits,
        gate_pass=(-delta >= .10*all_bits))


def verify(x, saved):
    if isinstance(x, dict):
        need(x.keys() == saved.keys(), "different fields")
        for key in x:
            verify(x[key], saved[key])
    elif isinstance(x, float):
        need(near(x, saved), "mismatched price")
    else:
        need(x == saved, "mismatched counts or gate")


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("stats", nargs="?", type=Path, default=HERE/"stats.txt")
    cli.add_argument("--print", action="store_true")
    args = cli.parse_args()
    plan = json.loads((HERE/"protocol.json").read_text())
    run = json.loads((HERE/"run.json").read_text())
    need(digest(HERE/"protocol.json") == run["protocol"] == PROTOCOL, "protocol")
    need(digest(HERE/"stats.txt") == run["stats"], "recorded table digest")
    need(digest(HERE/"meter.patch") == run["patch"], "patch digest")
    need(run["display"] == plan["decoded_sha256"], "display identity")
    result = compute(args.stats, plan["bytes"])
    if args.print:
        print(json.dumps(result, indent=2))
        return
    verify(result, json.loads((HERE/"results.json").read_text()))
    print("D1 counts, KT marginals, rank suffixes and stop decision match.")


if __name__ == "__main__":
    main()
