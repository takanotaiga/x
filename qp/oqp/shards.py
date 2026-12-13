#!/usr/bin/env python3
"""Lossless, deterministic, per-group gzip transport for OQP JSONL evidence."""
import argparse
import csv
import gzip
from hashlib import sha256
from io import BytesIO
import json
from pathlib import Path

import streams as st

MAX = 180*1024
RAW_MAX = 4*1024*1024


def line(obj):
    return (json.dumps(obj, separators=(",", ":"), allow_nan=False)+"\n").encode()


def compress(raw):
    buf = BytesIO()
    with gzip.GzipFile(fileobj=buf, filename="", mtime=0, mode="wb", compresslevel=9) as f:
        f.write(raw)
    return buf.getvalue()


def chunks(obj):
    raw = line(obj)
    zipped = compress(raw)
    if len(zipped) <= MAX and len(raw) <= RAW_MAX:
        yield raw, zipped
        return
    trials = obj.get("trials", [])
    if len(trials) < 2:
        raise ValueError("oversized record")
    # First prefer complete repeat boundaries. Split an individual repeat
    # into contiguous row ranges only if it still exceeds the byte budget.
    reps = sorted({t["rep"] for t in trials})
    ranges = ([r for r in trials if r["rep"] == k] for k in reps)
    if len(reps) == 1:
        half = len(trials)//2
        ranges = (trials[:half], trials[half:])
    for segment in ranges:
        yield from chunks(dict(obj, trials=segment))


def label(order, group, part):
    return f"{order:02d}-{group.replace('/', '-')}-{part:02d}.jsonl.gz"


def info(obj):
    series = obj.get("trials", [])
    return dict(trials=len(series), first_rep=series[0]["rep"] if series else "",
                first_row=series[0]["row"] if series else "",
                last_rep=series[-1]["rep"] if series else "",
                last_row=series[-1]["row"] if series else "")


def expected(meta):
    return ["metadata"]+["/".join(g[:3]) for g in st.groups(
        st.TOY if meta["synthetic"] else st.SHAPES)]


def pack(source, dest):
    blob = source.read_bytes()
    records = [json.loads(r) for r in blob.splitlines()]
    keys = expected(records[0]["meta"])
    dest.mkdir(exist_ok=False)
    index = []
    for order, (key, obj) in enumerate(zip(keys, records, strict=True)):
        if obj.get("group", "metadata") != key:
            raise ValueError("unexpected group")
        parts = list(chunks(obj))
        for part, (raw, zipped) in enumerate(parts, 1):
            name = label(order, key, part)
            (dest/name).write_bytes(zipped)
            index.append(dict(order=order, group=key, part=part, parts=len(parts), file=name,
                              **info(json.loads(raw)), bytes=len(zipped),
                              sha256=sha256(zipped).hexdigest(), raw_bytes=len(raw),
                              raw_sha256=sha256(raw).hexdigest(),
                              assembled_sha256=sha256(blob).hexdigest()))
    path = dest/"manifest.csv"
    with path.open("x", newline="") as f:
        w = csv.DictWriter(f, fieldnames=list(index[0]), lineterminator="\n")
        w.writeheader()
        w.writerows(index)
    if restore(path) != blob:
        raise ValueError("transport round-trip mismatch")


def restore(path):
    with path.open() as f:
        index = list(csv.DictReader(f))
    if not index:
        raise ValueError("empty manifest")
    result = bytearray()
    cursor = 0
    keys = ["metadata"]
    for order in range(1+len(st.SOLVERS)*len(st.PHASES)*len(st.SHAPES)):
        if cursor >= len(index):
            raise ValueError("incomplete group count")
        group = keys[order]
        parts = int(index[cursor]["parts"])
        if not 1 <= parts <= len(index)-cursor:
            raise ValueError("incomplete part count")
        obj = None
        for part in range(1, parts+1):
            entry = index[cursor]
            cursor += 1
            name = label(order, group, part)
            if (entry["group"] != group or entry["file"] != name or
                    (int(entry["order"]), int(entry["part"]), int(entry["parts"])) !=
                    (order, part, parts)):
                raise ValueError("unexpected order, group or filename")
            file = path.parent/name
            if not 0 < file.stat().st_size == int(entry["bytes"]) <= MAX:
                raise ValueError(f"bad compressed length: {name}")
            zipped = file.read_bytes()
            if sha256(zipped).hexdigest() != entry["sha256"]:
                raise ValueError(f"bad compressed hash: {name}")
            with gzip.GzipFile(fileobj=BytesIO(zipped)) as f:
                raw = f.read(RAW_MAX+1)
            if (not 0 < len(raw) == int(entry["raw_bytes"]) <= RAW_MAX or
                    sha256(raw).hexdigest() != entry["raw_sha256"]):
                raise ValueError(f"bad uncompressed length or hash: {name}")
            piece = json.loads(raw)
            if (piece.get("group", "metadata") != group or
                    any(str(v) != entry[k] for k, v in info(piece).items()) or line(piece) != raw):
                raise ValueError("trial inventory mismatch")
            if order == 0:
                if parts != 1:
                    raise ValueError("multiple metadata records")
                keys = expected(piece["meta"])
            if obj is None:
                obj = piece
            else:
                if dict(obj, trials=[]) != dict(piece, trials=[]):
                    raise ValueError("inconsistent split group")
                obj["trials"].extend(piece["trials"])
        result.extend(line(obj))
    if cursor != len(index) or {r["assembled_sha256"] for r in index} != {sha256(result).hexdigest()}:
        raise ValueError("unexpected rows or assembled hash mismatch")
    return bytes(result)


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("action", choices=["pack", "restore"])
    ap.add_argument("source", type=Path, help="raw JSONL or manifest.csv")
    ap.add_argument("dest", type=Path, help="new directory or new JSONL")
    args = ap.parse_args()
    if args.action == "pack":
        pack(args.source, args.dest)
    else:
        data = restore(args.source)
        with args.dest.open("xb") as out:
            out.write(data)
