"""Additional non-timed cold/update checks at odd and even dense sizes."""
from collections import Counter
import argparse
import numpy as np
from breadth import PRESETS, fixture
from compare import bridge, run_xqp, check


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--lib",required=True)
    args = ap.parse_args()
    lib = bridge(args.lib)
    counts = Counter()
    for name in PRESETS:
        for seed in range(100,201):
            n = 48+seed%64
            p,a,data = fixture(name,n,seed,5)
            for sample, result in zip(data,run_xqp(p,a,data,1e-7,lib),strict=True):
                status,x,y,*_ = result
                e = check(p,a,sample,x,y)
                if status!="solved" or not np.isfinite(e).all() or max(e)>1e-6:
                    raise ValueError((name,n,seed,status,e))
                counts[status] += 1
    print(dict(counts))


if __name__ == "__main__":
    main()
