"""Verify the previous solver, default and speculative rejections without timing."""
import argparse
from cold import PRESETS,generate
from compare import bridge,run_xqp


def same(a,b):
    return a[0]==b[0] and a[1].tobytes()==b[1].tobytes() and a[2].tobytes()==b[2].tobytes()


def main():
    ap=argparse.ArgumentParser()
    for name in ("lib","default-lib","prior-lib"):
        ap.add_argument("--"+name,required=True)
    args=ap.parse_args()
    opt,default,prior=map(bridge,(args.lib,args.default_lib,args.prior_lib))
    for seed in (11473,59051):
        tested=reset=accepted=bypass=0
        for name,sizes in PRESETS.items():
            for n in sizes:
                p,a,sample,_=generate(name,n,seed)
                new,off,old=[list(run_xqp(p,a,[sample],1e-7,lib))[0] for lib in (opt,default,prior)]
                if not same(off,old) or off[-1]!=old[-1]:
                    raise ValueError(f"default mismatch {name}-{n}")
                tested+=1
                steps=opt.xqp_diagnostic(6)
                if opt.xqp_diagnostic(7):
                    if not steps or new[0]!="solved":
                        raise ValueError("bad success count")
                    accepted+=1
                else:
                    if not same(new,old) or new[-1][-1]!=old[-1][-1]+int(steps>0):
                        raise ValueError(f"fallback mismatch {name}-{n}")
                    if steps:
                        reset+=1
                    else:
                        bypass+=1
        print(seed,"unchanged default",tested,"accepted",accepted,"resets",reset,"bypasses",bypass)


if __name__=="__main__":
    main()
