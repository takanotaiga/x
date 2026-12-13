"""Generate a timing-only instrumented copy of the v15 header and adapter."""
import argparse
from pathlib import Path


def after(s,key,extra):
    assert s.count(key)==1,key
    return s.replace(key,key+extra)


def main():
    ap=argparse.ArgumentParser()
    ap.add_argument("--source",type=Path,required=True)
    ap.add_argument("--out",type=Path,required=True)
    args=ap.parse_args()
    source,out=args.source,args.out
    assert source.resolve()!=out.resolve()
    out.mkdir(exist_ok=True)
    s=(source/"qp.hpp").read_text()
    prelude="""
#include <chrono>
namespace trace {
using clock=std::chrono::steady_clock;
inline thread_local double counters[13];
struct Time {
    int which;
    clock::time_point begin;
    explicit Time(int i):which(i),begin(clock::now()){}
    ~Time() { counters[which]+=std::chrono::duration<double>(clock::now()-begin).count(); }
};
}
"""
    s=after(s,"#pragma once",prelude)
    for i,key in enumerate((
          "bool same_pattern = false) {",
          "void solve(Vec& x, Vec& y) {",
          "static bool factor(Vec& a,int dim) {",
          "static void forward(const Vec& a,double *x,int dim) {",
          "static void backward(const Vec& a,Vec& x,int dim) {",
          "bool general(const Vec& q,const Vec& l,const Vec& u,Result& s) {",
          "bool condensed(const Vec& q,const Vec& l,const Vec& u,Result& s) {",
          "bool interior(const Vec& q, const Vec& l, const Vec& u, Result& s) {",
          "bool minres(const Vec& q,const Vec& l,const Vec& u,Result& s) {",
          "int r, size_t budget) {")):
        s=after(s,key,f" trace::Time elapsed({i});")
    (out/"qp.hpp").write_text(s)
    b=(source/"bridge.cpp").read_text()
    b=b.replace("auto* solver = new xqp::Solver(p.copy(),a.copy(),opt);","""
        for (double &v : trace::counters) v=0.;
        xqp::Csr h,g;
        { trace::Time elapsed(10); h=p.copy(); g=a.copy(); }
        auto* solver = new xqp::Solver(std::move(h),std::move(g),opt);""")
    b=b.replace("auto s = static_cast<xqp::Solver*>(ptr)->solve({q,q+n},{l,l+m},{u,u+m});","""
        xqp::Vec v,lo,hi;
        { trace::Time elapsed(11); v.assign(q,q+n); lo.assign(l,l+m); hi.assign(u,u+m); }
        auto s = static_cast<xqp::Solver*>(ptr)->solve(v,lo,hi);""")
    b=b.replace("std::copy(s.x.begin()", "{ trace::Time elapsed(12); std::copy(s.x.begin()")
    b=b.replace("s.y.end(),y);","s.y.end(),y); }")
    b+='\nextern "C" double xqp_sample(int k) noexcept { return k>=0 && k<13 ? trace::counters[k] : -1.; }\n'
    (out/"bridge.cpp").write_text(b)


if __name__=="__main__":
    main()
