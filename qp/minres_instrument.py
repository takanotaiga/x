"""Generate a throwaway counting header. Never overwrite qp.hpp."""
from pathlib import Path
from hashlib import sha256
import argparse
import re


def only(source,target,replacement):
    if source.count(target)!=1:
        raise RuntimeError("expected one match: "+target)
    return source.replace(target,replacement)


def main():
    ap=argparse.ArgumentParser()
    ap.add_argument("--out",type=Path,required=True)
    opts=ap.parse_args()
    assert opts.out.resolve()!=Path("qp.hpp").resolve()
    s=Path("qp.hpp").read_text()
    assert sha256(s.encode()).hexdigest()=="25eb9717b70bb37da41f28789a74c82f7e93603ec360aedfb973a4724f672404"
    s=only(s,"#pragma once",'#pragma once\n#include "minres_count.hpp"')
    s=s.replace("namespace xqp","namespace xcount")
    s=re.sub(r"\bdouble\b","probe::Real",s)
    s=s.replace("std::numeric_limits<probe::Real>","std::numeric_limits<double>")
    for name in ("abs","sqrt","fma","isfinite","hypot","round","ilogb","scalbn","frexp","copysign"):
        s=s.replace("std::"+name+"(","probe::"+name+"(")
    s=s.replace("std::hash<probe::Real>{}(","probe::hash(")
    s=s.replace("std::clamp(0.,","std::clamp(probe::Real(0.),")
    s=s.replace(",0.,1.);",",probe::Real(0.),probe::Real(1.));")
    s=s.replace("std::max(1.,mass)","std::max(probe::Real(1.),mass)")
    s=s.replace("std::min(1.,power(","std::min(probe::Real(1.),power(")
    s=only(s,"if (!a) return 1.;","if (!a) return probe::Real(1.);")
    s=only(s,"class Solver {",'#include "minres_metric.inc"\nclass Solver {')
    start=s.index("    bool minres(")
    end=s.index("    bool general(",start)
    part=s[start:end]
    prefix=r"""
    bool minres(const Vec& q,const Vec& l,const Vec& u,Result& s) {
        Vec x0,y0;
        if (probe::enabled) {
            x0=s.x; y0=s.y;
            probe::index+=x0.size()+y0.size();
        }
        bool used=false;
        int allowance=std::numeric_limits<int>::max(), start=s.krylov;
        if (attempt_face(q,l,u,s,probe::enabled,used,allowance,0)) return true;
        if (!used) return false;
        s.x.swap(x0); s.y.swap(y0);
        allowance-=s.krylov-start;
        if (allowance<=0) return false;
        return attempt_face(q,l,u,s,false,used,allowance,1);
    }
    bool attempt_face(const Vec& q,const Vec& l,const Vec& u,Result& s,
                      bool permit,bool& used,int& allowance,int retry) {
        probe::Ticket ticket(s.newton,retry,s.krylov);
        auto& rec=ticket.log;
        if (retry) rec.route="recovery";
        Metric metric(rec);
"""
    part=only(part,"    bool minres(const Vec& q,const Vec& l,const Vec& u,Result& s) {",prefix)
    part=only(part,"        int nb = int(work.size()), r = n+nb;",
              "        int nb = int(work.size()), r = n+nb;\n        rec.face=nb;")
    tag="        probe::Real scale = 1., norm2 = 0.;"
    part=only(part,tag,r"""
        auto true_residual=[&]() {
            p.symmetric_product(s.x,grad);
            probe::Real sum=0.;
            for (int t:work) {
                a.add(t,s.y[t],grad);
                auto v=a.dot(t,s.x)-(active[t]==1?u[t]:l[t]);
                sum+=v*v;
            }
            for (int j=0;j<n;++j) {
                auto v=grad[j]+q[j];
                sum+=v*v;
            }
            return probe::sqrt(sum);
        };
        probe::Real original=0.;
        if (permit) {
            auto start=probe::fp;
            if (!pins.empty() || !couplings.empty()) rec.route="pinned_or_pair";
            else metric.live=metric.build(p,a,work,left,dual_metric,opt.max_profile);
            rec.construction=probe::fp-start;
            if (metric.live) {
                used=true;
                original=true_residual();
                rec.initial=original.x;
                if (!probe::isfinite(original)) return false;
                metric.forward(v);
            }
        }
"""+tag)
    tag="        probe::Real initial = probe::sqrt(norm2), eta = initial;"
    part=only(part,tag,"        if (metric.live) scale/=metric.size_bound;\n"+tag)
    part=only(part,"if (!initial) { recover(); return true; }",
              'if (!initial) { recover(); rec.outcome="zero"; return !metric.live || !original; }')
    tag="        for (int it = 0; it < std::min(6LL*r,static_cast<long long>(ceiling)); ++it) {"
    part=only(part,tag,r"""
        ceiling=int(std::min(6LL*r,static_cast<long long>(ceiling)));
        allowance=rec.limit=std::min(allowance,ceiling);
        for (int it=0; it<allowance; ++it) {""")
    part=only(part,"            transform(v,primal);",
              "            if (metric.live) metric.transpose(v,primal,left); else transform(v,primal);")
    part=only(part,"            transform(grad,residual);",
              "            transform(grad,residual);\n            if (metric.live) metric.forward(residual);")
    part=only(part,"        transform(dx,primal);",
              "        if (metric.live) metric.transpose(dx,primal,left); else transform(dx,primal);")
    part=only(part,"        recover();\n        return",r"""        recover();
        if (metric.live) {
            auto actual=true_residual();
            rec.final=actual.x;
            bool predicted=probe::abs(eta)<=.1*opt.abs_tol*scale;
            if (!probe::isfinite(actual) || (actual>opt.abs_tol &&
                (predicted || actual>=original*(1.-1e-8)))) {
                rec.outcome="rollback";
                return false;
            }
        }
        rec.outcome="proposal";
        return""")
    opts.out.write_text(s[:start]+part+s[end:])


if __name__=="__main__":
    main()
