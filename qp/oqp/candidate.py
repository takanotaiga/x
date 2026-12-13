#!/usr/bin/env python3
"""OQP v14 repeat. Run one candidate; use the original scorer and archived v8 controls."""
import argparse
from contextlib import contextmanager
import csv
import gzip
import json
from pathlib import Path
import sys

import score
import shards
import streams as st

HEADER = "8ba5c068eaa84e08b670de7f6f434283d9520415afb9ba14b161b35fd0c8f3bd"
ARCHIVE = st.HERE / "evidence-v8" / "manifest.csv"
PREVIOUS = "f036a2d3a094448a1d1768bdf503be20b8421a6ca056165ba2c0c1caceb23d37"
SCORER = "99f54eded490a646127eab6c1f8d6c0c3965ed913017dba3cd5a048d569a5c7a"
TRANSPORT = "61b07a9b402eeb0c316d1855c289dae7172bbe8a5d29008b98aff44b7f4c728b"


@contextmanager
def candidate():
    header, tags = st.HEADER, st.SOLVERS
    try:
        st.HEADER, st.SOLVERS = HEADER, ("xqp",)
        yield
    finally:
        st.HEADER, st.SOLVERS = header, tags


def original_meta():
    if (st.digest(ARCHIVE), st.digest(score.__file__), st.digest(shards.__file__)) != (
            PREVIOUS, SCORER, TRANSPORT):
        raise ValueError("v8 archive index, scorer or transport changed")
    with ARCHIVE.open() as f:
        first = next(csv.DictReader(f))
    path = ARCHIVE.parent / first["file"]
    if st.digest(path) != first["sha256"]:
        raise ValueError("v8 metadata changed")
    with gzip.open(path, "rt") as f:
        return json.load(f)["meta"]


def provenance():
    return dict(previous=PREVIOUS, candidate=st.digest(__file__),
                plan=st.digest(st.HERE/"PLAN-v14.md"), scorer=SCORER,
                transport=TRANSPORT, phases=["cold", "ordered"], solvers=["xqp"])


def verify(meta):
    old = original_meta()
    expected = dict(old, header=HEADER, bridge=meta["bridge"], followup=provenance())
    if meta["synthetic"]:
        for k in ("synthetic", "cpu", "cpu_name", "platform", "compiler", "python", "packages", "streams"):
            expected[k] = meta[k]
    else:
        # Keep an explicit invalid-input record, never silently change a shape/reference.
        for name, info in meta["streams"].items():
            if name in old["streams"] and set(info) == {"input_error"}:
                expected["streams"][name] = info
    if meta != expected:
        raise ValueError("unregistered solver settings, input audit or host")


def run():
    import bench
    original = bench.bench

    def guarded(args, meta, public, lib, shapes, loaded):
        meta["followup"] = provenance()
        verify(meta)
        if args.resume and not (args.out/"metadata.json").is_file():
            raise ValueError("resume requires an existing journal")
        groups = list(st.groups(shapes))
        if (st.SOLVERS != ("xqp",) or st.PHASES != ("cold", "ordered") or len(groups) != 8
                or (not args.synthetic and sum(g[3] for g in groups) != 850)):
            raise ValueError("wrong scope or budget")
        original(args, meta, public, lib, shapes, loaded)

    bench.bench = guarded
    with candidate():
        bench.main()


def join(result, rows, old, archived):
    """Append prior denominators and mutual comparisons; never change a candidate row."""
    if result["meta"]["synthetic"] != old["meta"]["synthetic"]:
        raise ValueError("cannot compare synthetic to measured")
    for label, phase, subset in (("cold", "cold", slice(None)),
                                  ("startup", "ordered", slice(1)),
                                  ("update", "ordered", slice(1, None))):
        dest = result["phases"][label]
        for solver in st.SOLVERS:
            tag = "xqp_v8" if solver == "xqp" else solver
            dest["solvers"][tag] = old["phases"][label]["solvers"][solver]
            pairs = {seq: score.pair(rows[phase, seq, "xqp"][subset],
                                    archived[phase, seq, solver][subset])
                     for seq in result["streams"]}
            dest["reference_over_xqp"][tag] = dict(**score.macro(list(pairs.values())),
                                                    sequences=pairs)
    for seq, section in result["streams"].items():
        fresh = section["complete_stream_us"]["xqp"]
        for solver, total in old["streams"][seq]["complete_stream_us"].items():
            tag = "xqp_v8" if solver == "xqp" else solver
            section["complete_stream_us"][tag] = total
            section["reference_over_xqp"][tag] = total/fresh if total and fresh else None


def compare(path):
    with candidate():
        data, rows = score.score(path)
    verify(data["meta"])
    if not data["meta"]["synthetic"]:
        join(data, rows, *score.score(ARCHIVE))
    return data, rows


def export(path, entries):
    if path:
        entries = list(entries)
        with path.open("w", newline="") as out:
            writer = csv.DictWriter(out, list(entries[0]), lineterminator="\n")
            writer.writeheader()
            writer.writerows(entries)


def main():
    if sys.argv[1:2] == ["run"]:
        del sys.argv[1]
        run()
        return
    ap = argparse.ArgumentParser(description=__doc__)
    sub = ap.add_subparsers(dest="action", required=True)
    for action in ("pack", "restore"):
        op = sub.add_parser(action)
        op.add_argument("source", type=Path)
        op.add_argument("dest", type=Path)
    op = sub.add_parser("score")
    op.add_argument("source", type=Path)
    op.add_argument("--rows", type=Path)
    op.add_argument("--groups", type=Path)
    args = ap.parse_args()
    if args.action == "score":
        result, rows = compare(args.source)
        export(args.rows, (r for group in rows.values() for r in group))
        export(args.groups, score.group_rows(result))
        print(json.dumps(result, allow_nan=False, indent=2))
    else:
        with candidate():
            if args.action == "pack":
                shards.pack(args.source, args.dest)
            else:
                data = shards.restore(args.source)
                with args.dest.open("xb") as f:
                    f.write(data)


if __name__ == "__main__":
    main()
