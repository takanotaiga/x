#!/usr/bin/env python3
"""Extract only the manifest's 41 verified numeric files into a new directory."""
import argparse
from pathlib import Path
from zipfile import ZipFile
import streams as st


def extract(archive, dest):
    selected = {}
    with ZipFile(archive) as z:
        if z.comment.decode() != st.REVISION:
            raise ValueError("unexpected source revision")
        for (group, name), match in st.manifest().items():
            path = f"qpOASES-{st.REVISION}/testing/cpp/data/oqp/{group}/{name}"
            if z.getinfo(path).file_size != match[0]:
                raise ValueError(f"wrong size for {group}/{name}")
            raw = z.read(path)
            if st.blob(raw) != match:
                raise ValueError(f"wrong digest for {group}/{name}")
            selected[group, name] = raw
    dest.mkdir(parents=True, exist_ok=False)
    for (group, name), raw in selected.items():
        (dest/group).mkdir(exist_ok=True)
        (dest/group/name).write_bytes(raw)
    print("Numeric files:", len(selected), "Archive SHA-256:", st.digest(archive))


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("archive", type=Path)
    ap.add_argument("destination", type=Path)
    args = ap.parse_args()
    extract(args.archive, args.destination)
