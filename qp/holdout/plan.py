"""Metadata only. Never open a matrix member or parse the OPT column."""
import argparse
import csv
from hashlib import sha256
from pathlib import Path
import sys
from zipfile import ZipFile

COMMIT = "afa738d9a66aca7f5ae223034c72f2e9c6866aff"
TABLE = "cde81a616bbcb6379190ce845295be034c6676ca247e4484d5d8b7ead0daf4ce"
SOLVERS = ("xqp", "osqp", "piqp", "proxqp")
TIERS = ((256, 1000, 2), (1000, 5000, 4), (5000, 20000, 6), (20000, 100000, 10))


def inventory(archive, objectives):
    raw = Path(objectives).read_bytes()
    if sha256(raw).hexdigest() != TABLE:
        raise ValueError("unexpected public metadata table")
    meta = {}
    for line in raw.decode("latin1").splitlines():
        f = line.split()
        if len(f) == 7 and f[1].isdigit() and f[2].isdigit():
            meta[f[0].upper()] = tuple(map(int, f[1:6]))
    with ZipFile(archive) as z:
        if z.comment.decode() != COMMIT:
            raise ValueError("unexpected archive revision")
        names = [Path(s).stem for s in z.namelist() if s.endswith(".mat")]
    rows = []
    for name in names:
        m, n, nz, qn, qnz = meta.pop(name.replace("_", ""))
        if n <= 256:
            continue
        tier, seconds = next((i, cap) for i, (a, b, cap) in enumerate(TIERS, 1) if a < n <= b)
        digest = sha256(("xqp-mm-holdout-v1/" + name).encode("ascii")).hexdigest()
        rows.append(dict(case=name, n=n, m_original=m, nz=nz, qn=qn, qnz=qnz,
                         tier=tier, seconds=seconds, order=digest))
    if meta or len(names) != 138 or len(rows) != 96:
        raise ValueError("archive and metadata do not match")
    rows.sort(key=lambda r: (r["tier"], r["order"]))
    seen = set()
    for row in rows:
        row.pop("order")
        row["stage"] = "rest" if row["tier"] in seen else "smoke"
        seen.add(row["tier"])
    return rows


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--archive", required=True)
    ap.add_argument("--objectives", required=True)
    args = ap.parse_args()
    rows = inventory(args.archive, args.objectives)
    out = csv.DictWriter(sys.stdout, fieldnames=list(rows[0]), lineterminator="\n")
    out.writeheader()
    out.writerows(rows)
