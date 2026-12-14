#include "quotient.hpp"
#include <cassert>

using namespace quotient;
int main() {
    Problem d{};
    d.n=3; d.m=6;
    for (int i=0; i<3; ++i) {
        d.p[4*i]=1.;
        d.q[i]=-1.;
        d.rows[i]={1,{i},{1.}};
        d.l[i]=-2.; d.u[i]=2.;
    }
    d.rows[3]={2,{0,1},{1.,-1.}};
    d.rows[4]={2,{1,2},{1.,-1.}};
    d.rows[5]={2,{0,2},{2.,-2.}};
    d.l[3]=d.u[3]=.25;
    d.l[4]=d.u[4]=-.5;
    d.l[5]=d.u[5]=-.5;
    Cold s;
    double x[3], y[6];
    assert(s.solve(d,x,y)==Code::ok);
    assert(x[0]-x[1]==.25 && x[1]-x[2]==-.5);
    d.l[5]=d.u[5]=0.;
    assert(s.solve(d,x,y)==Code::inconsistent);
    d.rows[5].val[0]=3.;
    assert(s.solve(d,x,y)==Code::unsupported);
    d.m=3;
    d.p[1]=d.p[3]=2.;
    assert(s.solve(d,x,y)==Code::curvature);
    d.p[1]=d.p[3]=1.;
    assert(s.solve(d,x,y)==Code::curvature);
    d.p[1]=d.p[3]=0.;
    d.p[0]=0.;
    d.l[0]=-infinity; d.u[0]=infinity; // unbounded along x0, q0=-1
    assert(s.solve(d,x,y)==Code::curvature);
}
