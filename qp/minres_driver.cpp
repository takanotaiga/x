#include "qp.hpp"
#include "measured.hpp"
#include <cstring>

// Untimed experiment on trusted, generated sorted CSR only.
struct Matrix {
    int n;
    const int *off,*idx;
    const double* val;
    template<class T> T copy() const {
        T a;
        a.ptr.assign(off,off+n+1);
        a.col.assign(idx,idx+off[n]);
        a.val.assign(val,val+off[n]);
        return a;
    }
};
static bool equal(const xcount::Vec& x,const xqp::Vec& ref) {
    if (x.size()!=ref.size()) return false;
    for (size_t i=0;i<x.size();++i)
        if (std::memcmp(&ref[i],&x[i].x,sizeof(double))) return false;
    return true;
}

extern "C" int run(Matrix p, Matrix a,const double* q,const double* l,const double* u,
                   int active,double* x,double* y,double* cert,std::uint64_t* out) noexcept {
    try {
        probe::reset(active!=0);
        auto s=xcount::Solver(p.copy<xcount::Csr>(),a.copy<xcount::Csr>()).solve(
            {q,q+p.n},{l,l+a.n},{u,u+a.n});
        out[0]=probe::fp;
        out[1]=probe::index;
        out[2]=s.krylov;
        out[3]=s.sweeps;
        out[4]=s.newton;
        out[5]=s.factorizations;
        out[6]=probe::visits.size();
        out[7]=s.certificate.size();
        if (!active) {
            auto ref=xqp::Solver(p.copy<xqp::Csr>(),a.copy<xqp::Csr>()).solve(
                {q,q+p.n},{l,l+a.n},{u,u+a.n});
            if (int(ref.status)!=int(s.status) || ref.krylov!=s.krylov ||
                ref.sweeps!=s.sweeps || ref.newton!=s.newton ||
                ref.factorizations!=s.factorizations || !equal(s.x,ref.x) ||
                !equal(s.y,ref.y) || !equal(s.certificate,ref.certificate)) return -2;
        }
        if (int(s.x.size())!=p.n || int(s.y.size())!=a.n ||
            int(s.certificate.size())>std::max(p.n,a.n)) return -3;
        for (int i=0;i<p.n;++i) x[i]=s.x[i].x;
        for (int i=0;i<a.n;++i) y[i]=s.y[i].x;
        for (size_t i=0;i<s.certificate.size();++i) cert[i]=s.certificate[i].x;
        return int(s.status);
    } catch (...) {return -1;}
}

extern "C" int visit(size_t i,std::uint64_t* out,double* values,const char** text) noexcept {
    if (i>=probe::visits.size()) return -1;
    const auto& r=probe::visits[i];
    out[0]=r.call;out[1]=r.round;out[2]=r.face;out[3]=r.limit;
    out[4]=r.terms;out[5]=r.slots;out[6]=r.peak;out[7]=r.square;
    out[8]=r.steps;out[9]=r.arithmetic;out[10]=r.surcharge;
    out[11]=r.construction;out[12]=r.tri;
    values[0]=r.condition;values[1]=r.initial;values[2]=r.final;
    text[0]=r.route;text[1]=r.outcome;
    return 0;
}
