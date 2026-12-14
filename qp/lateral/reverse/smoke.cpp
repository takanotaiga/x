#include "reverse.hpp"
#include <cassert>
#include <limits>
#include <utility>

using reverse_path::check;
using reverse_path::Workspace;
template<int N>
void exercise() {
    double p[N*N]{}, q[N]{}, l[2*N], u[2*N], x[N], y[2*N];
    Workspace<N> a;
    for (int j=0; j<2*N; ++j) { l[j]=-1.; u[j]=1.; }
    for (int i=0; i<N; ++i) p[i*N+i]=1.;
    for (int t=0; t<2*N; ++t) {
        // Move a single planted box contact from either end of the path.
        int k=t%N;
        for (int i=0; i<N; ++i) { p[i*N+i]+=0.25; q[i]=0.; }
        double s=t<N ? 1. : -1.;
        q[k]=-s*(p[k*N+k]+.75);
        assert(a.solve(p,q,l,u,x,y));
        assert(std::abs(x[k]-s)<1.e-12 && std::abs(y[k]-s*.75)<1.e-12);
        assert(check<N>(p,q,l,u,x,y));
        x[k]=s*1.01;
        assert(!check<N>(p,q,l,u,x,y));
    }
    for (int i=0; i<N; ++i) { p[i*N+i]=1.; q[i]=0.; }
    // A difference contact, with no box multiplier.
    q[0]=1.; q[1]=-1.;
    assert(a.solve(p,q,l,u,x,y));
    assert(std::abs(x[0]+.5)<1.e-12 && std::abs(y[N+1]-.5)<1.e-12);
    y[N+1]*=-1.;
    assert(!check<N>(p,q,l,u,x,y));
    p[0]=-1.;
    assert(!a.solve(p,q,l,u,x,y));
    p[0]=std::numeric_limits<double>::quiet_NaN();
    assert(!a.solve(p,q,l,u,x,y));
    p[0]=1.;
    assert(a.solve(p,q,l,u,x,y));
    // over-cap set, bad center / incompatible row and nonfinite arithmetic
    if constexpr (N>12) {
        std::fill_n(q,N,-2.);
        assert(!a.solve(p,q,l,u,x,y));
    }
    std::fill_n(q,N,0.);
    l[0]=2.;
    assert(!a.solve(p,q,l,u,x,y));
    l[0]=-1.;
    q[0]=std::numeric_limits<double>::infinity();
    assert(!a.solve(p,q,l,u,x,y));
}
int main() {
    exercise<4>(); exercise<19>(); exercise<50>();
}
