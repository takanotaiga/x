"""Untimed equality check of v14, default and optional results after reset."""
import argparse
from channels import PRESETS,generate
from compare import bridge,run_xqp


def same(a,b):
    return a[0]==b[0] and a[1].tobytes()==b[1].tobytes() and a[2].tobytes()==b[2].tobytes()


def main():
    parser=argparse.ArgumentParser()
    for name in ("lib","default-lib","prior-lib"):
        parser.add_argument("--"+name,required=True)
    args=parser.parse_args()
    opt,default,prior=map(bridge,(args.lib,args.default_lib,args.prior_lib))
    for seed in (41129,80387):
        tested=reset=accepted=bypass=0
        for name,sizes in PRESETS.items():
            for n in sizes:
                p,a,data,_=generate(name,n,seed,6)
                runs=[run_xqp(p,a,data,1e-7,lib) for lib in (opt,default,prior)]
                for step,(new,off,old) in enumerate(zip(*runs,strict=True)):
                    if not same(off,old) or off[-1]!=old[-1]:
                        raise ValueError(f"default mismatch {name}-{n} step {step}")
                    tested+=1
                    attempts=opt.xqp_diagnostic(4)
                    if opt.xqp_diagnostic(5):
                        if not attempts or new[0]!="solved":
                            raise ValueError("bad predictor accounting")
                        accepted+=1
                    else:
                        if not same(new,old) or new[-1][-1]!=old[-1][-1]+attempts:
                            raise ValueError(f"fallback mismatch {name}-{n} step {step}")
                        if attempts:
                            reset+=1
                        elif step>0:
                            bypass+=1
        print(seed,"unchanged default",tested,"accepted",accepted,"resets",reset,"bypasses",bypass)


if __name__=="__main__":
    main()
