"""Correctness checks at additional sparse dimensions, separate from timing."""
import argparse
from collections import Counter
import numpy as np
from compare import bridge, run_xqp, check
from stress import PRESETS, fixture


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--lib",required=True)
    args = ap.parse_args()
    lib = bridge(args.lib)
    failures = 0
    for name in PRESETS:
        counts = Counter()
        for seed in range(400,424):
            n = (12+seed%4)**2
            p,a,data = fixture(name,n,seed,4)
            for k,(sample,result) in enumerate(zip(data,run_xqp(p,a,data,1e-7,lib),strict=True)):
                status,x,y,*_ = result
                e = check(p,a,sample,x,y)
                if status!="solved" or not np.isfinite(e).all() or max(e)>1e-6:
                    print(name,n,seed,k,status,e)
                    failures += 1
                counts[status] += 1
        print(name,dict(counts))
    if failures:
        raise SystemExit("one or more stress calls did not pass")


if __name__ == "__main__":
    main()
