// Benchmark adapter only. Inputs are already in each solver's native format.
// The timed region includes owning copies and all validation inside xqp.
#include "qp.hpp"
#include <chrono>

using Clock = std::chrono::steady_clock;
// Diagnostic outside the timed section. Keep the original stats ABI and
// allow the same adapter to be built with pre-elimination headers.
static thread_local int last_route = -1, last_prediction = -1;
template<class T> static int prediction(const T& value) {
    if constexpr (requires { value.predicted; }) return int(value.predicted);
    return -1;
}
extern "C" int xqp_prediction() noexcept { return last_prediction; }
template<class T> static int route(const T& value) {
    if constexpr (requires { value.pin_attempted; value.pin_solved; })
        return value.pin_solved ? 2 : value.pin_attempted ? 1 : 0;
    return -1;
}
extern "C" int xqp_pin_route() noexcept { return last_route; }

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
        last_route = route(s);
        last_prediction = prediction(s);
        std::copy(s.x.begin(),s.x.end(),x);
        std::copy(s.y.begin(),s.y.end(),y);
        stats[0] = s.newton; stats[1] = s.admm; stats[2] = s.factorizations;
        return static_cast<int>(s.status);
    } catch (...) { return -1; }
}
