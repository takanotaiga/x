"""Single run of the structured sequence for path and work counts only."""
import argparse
import csv
import sys
from channels import PRESETS,generate
from compare import run_xqp,bridge
from gap import bounds


def main():
    ap=argparse.ArgumentParser()
    ap.add_argument("--lib",required=True)
    ap.add_argument("--seed",type=int,default=41129)
    args=ap.parse_args()
    lib=bridge(args.lib)
    out=csv.writer(sys.stdout,lineterminator="\n")
    out.writerow(("case n step status kkt_ok setup_us solve_us newton admm factors "
                  "interior sweeps krylov band projection accepted predicted").split())
    for name,sizes in PRESETS.items():
        for n in sizes:
            p,a,data,_=generate(name,n,args.seed,6)
            for k,(status,x,y,setup,solve,_,stats) in enumerate(run_xqp(p,a,data,1e-7,lib)):
                checked=max(bounds(p,a,data[k],x,y))<=1e-6 and status=="solved"
                out.writerow([name,n,k,status,int(checked),round(setup*1e6,2),round(solve*1e6,2),*stats,
                              *(lib.xqp_diagnostic(i) for i in range(6)),lib.xqp_prediction()])
                sys.stdout.flush()


if __name__=="__main__":
    main()
