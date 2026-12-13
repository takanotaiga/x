// Offline benchmark adapter: common dense column-major inputs, owned xqp storage.
#include "qp.hpp"

namespace {
constexpr int n = 50, m = 100;
xqp::Csr csr(const double* a, int rows, bool triangle) {
    xqp::Csr r;
    r.ptr.reserve(rows+1);
    const int reserve = triangle ? n*(n+1)/2 : rows*n;
    r.col.reserve(reserve);
    r.val.reserve(reserve);
    for (int i=0; i<rows; ++i) {
        for (int j=0; j<(triangle ? i+1 : n); ++j) {
            const double v = a[j*rows+i];
            if (v == 0.) continue;
            r.col.push_back(j);
            r.val.push_back(v);
        }
        r.ptr.push_back(static_cast<int>(r.col.size()));
    }
    return r;
}
}

extern "C" void* create(const double* p, const double* a, double tol, int accel) noexcept {
    try {
        xqp::Options opt;
        opt.abs_tol = opt.rel_tol = tol;
        opt.accelerate_cold = accel != 0;
        return new xqp::Solver(csr(p,n,true), csr(a,m,false), opt);
    } catch (...) { return nullptr; }
}
extern "C" int solve(void* ptr, const double* q, const double* l, const double* u,
                     double* x, double* y) noexcept {
    try {
        const auto s = static_cast<xqp::Solver*>(ptr)->solve({q,q+n},{l,l+m},{u,u+m});
        if (s.status != xqp::Status::solved) return static_cast<int>(s.status);
        if (s.x.size()!=n || s.y.size()!=m) return -2;
        std::copy(s.x.begin(),s.x.end(),x);
        std::copy(s.y.begin(),s.y.end(),y);
        return 0;
    } catch (...) { return -1; }
}
extern "C" void release(void* ptr) noexcept { delete static_cast<xqp::Solver*>(ptr); }
