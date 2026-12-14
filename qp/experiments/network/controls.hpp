// Benchmark-only controls. None are dependencies of network.hpp.
#pragma once
#include "problem.hpp"
#include <memory>
namespace network {
inline constexpr double eps=1.e-9;
struct Method {
    virtual ~Method()=default;
    virtual int call(Problem&,double*,double*)=0;
};
std::unique_ptr<Method> make_prox(int n, int m);
std::unique_ptr<Method> control(int which,int n,int m);
inline void dense(const Problem& d, int first, double* a) {
    std::fill_n(a,(d.m-first)*d.n,0.);
    for (int i=first; i<d.m; ++i)
        for (int j=0; j<d.rows[i].size; ++j)
            a[d.rows[i].col[j]*(d.m-first)+i-first]=d.rows[i].val[j];
}
} // namespace network
