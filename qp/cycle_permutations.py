"""Shuffle signed ring rows and variables; check all emitted proofs exactly."""
import argparse
from collections import Counter
import math
import random
from cycle_check import verify


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--driver",required=True)
    args = ap.parse_args()
    statuses = Counter()
    bad = 0
    for seed in range(200):
        rng = random.Random(seed)
        n = rng.randrange(12,384)
        nodes = list(range(n))
        rng.shuffle(nodes)
        rows = []
        for i,j in zip(nodes,nodes[1:]+nodes[:1],strict=True):
            c = math.ldexp(rng.choice((1.,-3.,5.,-7.)),rng.randrange(-4,5))
            lo,hi = (-math.inf,0.) if c>0 else (0.,math.inf)
            if rng.randrange(3)==0:
                lo=hi=0.
            rows.append((i,j,c,lo,hi))
        rng.shuffle(rows)
        for blocked in (False,True):
            if blocked:
                i,j,c,lo,hi=rows[0]
                rows[0] = (i,j,c,lo if math.isinf(lo) else -c,hi if math.isinf(hi) else -c)
            result = verify([0.]*n,rows,args.driver,8 if n>=128 else 100000)
            expected = "primal_infeasible" if blocked else "solved"
            statuses[expected,result] += 1
            if result!=expected:
                print(seed,n,expected,result)
                bad += 1
    print(dict(statuses))
    if bad:
        raise SystemExit(f"{bad} unexpected results")


if __name__=="__main__":
    main()
