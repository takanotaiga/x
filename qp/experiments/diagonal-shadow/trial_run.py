"""Guard a single Linux trial_dev cold replay. Never overwrites an existing run."""
import argparse
import os
import pathlib
import resource
import subprocess
import time


def sample(cpu):
    with open("/proc/stat") as proc:
        for line in proc:
            if line.startswith(f"cpu{cpu} "):
                values = [int(x) for x in line.split()[1:9]]
                return values[3], sum(values)
    raise ValueError("unknown cpu")


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("binary", type=pathlib.Path)
    p.add_argument("raw", type=pathlib.Path)
    p.add_argument("--cpu", type=int, required=True)
    args = p.parse_args()
    if args.cpu not in os.sched_getaffinity(0):
        raise ValueError("cpu not in current affinity")
    os.sched_setaffinity(0, {args.cpu})
    limit = 4 << 30
    soft, hard = resource.getrlimit(resource.RLIMIT_AS)
    limit = min(x for x in (limit, soft, hard) if x != resource.RLIM_INFINITY)
    resource.setrlimit(resource.RLIMIT_AS, (limit, limit))
    before = sample(args.cpu)
    time.sleep(2)
    after = sample(args.cpu)
    idle = (after[0] - before[0]) / max(1, after[1] - before[1])
    print(f"cpu={args.cpu} idle={idle:.3f} limit={limit}", flush=True)
    if idle < .90:
        raise SystemExit("CPU too busy; replay NOT started")
    with args.raw.open("xb") as log:
        subprocess.run([str(args.binary.resolve())], check=True,
                       stdout=log, timeout=420, stdin=subprocess.DEVNULL)


if __name__ == "__main__":
    main()
