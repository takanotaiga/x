#include "network.hpp"
#include <cassert>
#include <limits>

using namespace network;
int main() {
    Solver s;
    Problem d{};
    d.n=4; d.m=6;
    double center[]={.5,2.,0.,0.};
    double x[4],y[6];
    for (int i=0; i<d.n; ++i) {
        d.p[i*d.n+i]=i==2 ? 2. : 1.;
        d.rows[i]={1,{i},{1.}};
        d.l[i]=-1.; d.u[i]=1.;
    }
    d.l[0]=0.; d.l[1]=1.25; d.u[1]=3.;
    d.rows[4]={2,{0,1},{2.,-1.}};
    d.rows[5]={3,{0,2,3},{.5,.5,1.}};
    d.l[4]=-3.; d.u[4]=-.75;
    d.l[5]=-1.; d.u[5]=.75;
    d.q[0]=-1.8; d.q[1]=-2.; d.q[2]=d.q[3]=-1.;
    Trace t;
    assert(s.solve(d,center,x,y,t));
    assert(t.eliminated==1 && t.residual_rows==1);
    assert(std::abs(y[4]-.31170212765957445)<1.e-11);
    assert(std::abs(y[5]-.7914893617021277)<1.e-11);
    d.rows[4].val[0]=.5; d.p[0]=2.;
    assert(s.solve(d,center,x,y,t));
    assert(t.eliminated==0 && std::abs(x[0]-.71)<1.e-12);
    y[5]=-y[5];
    assert(!check(d,center,x,y));
    d.p[0]=std::numeric_limits<double>::quiet_NaN();
    assert(!s.solve(d,center,x,y,t));
    d.p[0]=2.;
    center[1]=0.;
    assert(!s.solve(d,center,x,y,t));
}
