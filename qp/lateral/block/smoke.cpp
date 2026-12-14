#include "block.hpp"
#include <cassert>
#include <limits>

template<int N>
void test() {
    double p[N*N]{}, q[N]{}, l[2*N], u[2*N], x[N], y[2*N];
    for (int i=0; i<N; ++i) p[i*N+i]=1.;
    for (int i=0; i<2*N; ++i) { l[i]=-1.; u[i]=1.; }
    path_block::Workspace<N> b;
    path_block::Trace t;
    // Saturate every variable: zero-dimensional reduced problem.
    std::fill_n(q,N,-2.);
    assert(b.solve(p,q,l,u,x,y,t));
    assert(t.sparse_miss && t.projections==2);
    for (int i=0; i<N; ++i) assert(x[i]==1. && y[i]==1.);
    // Reverse every sign, requiring a block release then re-entry.
    std::fill_n(q,N,2.);
    assert(b.solve(p,q,l,u,x,y,t));
    assert(!t.sparse_miss && t.projections==3);
    for (int i=0; i<N; ++i) assert(x[i]==-1. && y[i]==-1.);
    // Release and return to the sparse path.
    std::fill_n(q,N,0.);
    assert(b.solve(p,q,l,u,x,y,t) && t.projections==2);
    assert(b.solve(p,q,l,u,x,y,t) && t.projections==0);
    // Active differences only, then add a pin via D[0].
    for (int i=0; i<N; ++i) {
        double s=i%2==0 ? 1. : -1.;
        q[i]=-s*(.5+(i>0 ? .125 : 0.)+(i+1<N ? .125 : 0.));
    }
    assert(b.solve(p,q,l,u,x,y,t) && t.sparse_miss);
    for (int i=0; i<N; ++i) assert(std::abs(x[i]-(i%2 ? -.5 : .5))<1.e-12);
    l[N]=-.5; u[N]=.5;
    q[0]-=.25;
    assert(b.solve(p,q,l,u,x,y,t) && !t.sparse_miss);
    assert(std::abs(y[N]-.25)<1.e-12);
    // Invalid constant center and nonfinite arithmetic must not pass.
    l[0]=1.25;
    assert(!b.solve(p,q,l,u,x,y,t));
    l[0]=-1.;
    q[0]=std::numeric_limits<double>::quiet_NaN();
    assert(!b.solve(p,q,l,u,x,y,t));
}
int main() { test<19>(); test<50>(); }
