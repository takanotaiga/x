#pragma once
// Fixed audit fixture only. The native race never changes the deployed xqp header.
#include <memory>
namespace native {
constexpr int N=50, M=100;
constexpr double eps=1.e-9;
struct Problem { double p[N*N], q[N], a[M*N], l[M], u[M]; };
struct Method {
    virtual ~Method() = default;
    virtual void prepare(Problem&, bool changed, bool warm)=0;
    virtual int solve(double* x, double* y)=0;  // 0 = exact solver success status
};
std::unique_ptr<Method> make_prox();
}
