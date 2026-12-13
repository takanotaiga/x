// Benchmark adapter only. Inputs are already in each solver's native format.
// The timed region includes owning copies and all validation inside xqp.
#include "qp.hpp"
#include <chrono>

using Clock = std::chrono::steady_clock;
struct Matrix {
    int rows;
    const int *ptr, *col;
    const double* val;
    xqp::Csr copy() const {
        int k = ptr[rows];
        return {{ptr,ptr+rows+1},{col,col+k},{val,val+k}};
    }
};
extern "C" void* xqp_create(Matrix p, Matrix a, double tol, double* secs) noexcept {
    try {
        auto begin = Clock::now();
        xqp::Options opt;
        opt.abs_tol = opt.rel_tol = tol;
        auto* solver = new xqp::Solver(p.copy(),a.copy(),opt);
        *secs = std::chrono::duration<double>(Clock::now()-begin).count();
        return solver;
    } catch (...) { return nullptr; }
}
extern "C" void xqp_destroy(void* ptr) noexcept { delete static_cast<xqp::Solver*>(ptr); }
extern "C" int xqp_solve(void* ptr, int n, int m, const double* q, const double* l, const double* u,
                         double* x, double* y, double* secs, int* stats) noexcept {
    try {
        auto begin = Clock::now();
        auto s = static_cast<xqp::Solver*>(ptr)->solve({q,q+n},{l,l+m},{u,u+m});
        *secs = std::chrono::duration<double>(Clock::now()-begin).count();
        std::copy(s.x.begin(),s.x.end(),x);
        std::copy(s.y.begin(),s.y.end(),y);
        stats[0] = s.newton; stats[1] = s.admm; stats[2] = s.factorizations;
        return static_cast<int>(s.status);
    } catch (...) { return -1; }
}
