#!/usr/bin/env python3
"""Fetch only the manifest-listed raw model and point files, never code."""
import argparse
from pathlib import Path
import subprocess
import qplib_io as q


def download(root):
    root.mkdir(exist_ok=True, parents=True)
    for item in q.manifest():
        name, ext = item["id"], item["format"]
        path = root/(name+"."+ext)
        if not path.exists():
            temp = path.with_suffix("."+ext+".part")
            subprocess.run(["curl", "-fsSL", "--compressed", "--retry", "2", "--max-time", "90",
                            f"https://qplib.zib.de/{ext}/{path.name}", "-o", str(temp)], check=True)
            if temp.stat().st_size != int(item["bytes"]) or q.digest(temp) != item["sha256"]:
                raise ValueError("changed HTTP source: "+path.name)
            temp.replace(path)
        q.input_file(root, name, ext)


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("root", type=Path)
    download(ap.parse_args().root)
