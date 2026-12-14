"""Run once from nearest_neighbor/oneshot after build and freeze checks."""
import json
from pathlib import Path
import subprocess
import sys

sizes = (262147, 1000003)
rounds = 7
laws = ("broad", "skew30")


def seeds(path):
    values = json.loads(Path(path).read_text())
    if (not isinstance(values, list) or len(values) != 3
            or any(type(s) is not int or not 0 < s < 2**63 for s in values)
            or len(set(values)) != len(values)):
        raise ValueError("expected 3 distinct positive 63-bit seeds")
    return values


def jobs(values):
    for i, n in enumerate(sizes):
        for j, seed in enumerate(values):
            modes = ["cold", "pool"]
            if (i + j) % 2:
                modes.reverse()
            for mode in modes:
                yield mode, n, seed


if __name__ == "__main__":
    bench, seed_file, output = sys.argv[1:]
    results = Path(output)
    results.mkdir()
    for mode, n, seed in jobs(seeds(seed_file)):
        print(mode, n, seed, flush=True)
        path = results / f"{mode}-{n}-{seed}.csv"
        with path.open("x") as target:
            subprocess.run([bench, mode, str(n), str(seed), str(rounds)],
                           stdout=target, check=True)
