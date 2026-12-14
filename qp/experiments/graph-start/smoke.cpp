#include "graph.hpp"
#include <cassert>
using namespace graph_start;

int main() {
    Problem d{};
    d.n=3; d.m=6;
    double t[]={.5,1.,2.}, c[3];
    for (int i=0; i<3; ++i) {
        d.p[3*i+i]=1./(t[i]*t[i]);
        d.rows[i]={1,{i},{1.}};
        d.l[i]=-1.; d.u[i]=1.;
    }
    d.rows[3]={2,{0,1},{2.,-1.}};
    d.rows[4]={2,{1,2},{1.,-.5}};
    d.rows[5]={2,{0,2},{-4.,1.}};
    d.l[3]=d.u[3]=.25;
    d.l[4]=d.u[4]=-.125;
    d.l[5]=d.u[5]=-.25;
    Graph graph;
    Trace tr;
    assert(graph.initialize(d,t,c,tr)==Route::recovered && tr.certified);
    assert(2.*c[0]-c[1]==.25 && c[1]-.5*c[2]==-.125);
    d.l[5]=d.u[5]=0.;
    tr={};
    assert(graph.initialize(d,t,c,tr)==Route::no_grid && !tr.certified);
    // Nonempty intersection, no strict point: opposite inequalities touch.
    d.m=5;
    d.rows[4]={2,{0,1},{-2.,1.}};
    d.l[3]=d.l[4]=-1.; d.u[3]=d.u[4]=0.;
    tr={};
    assert(graph.initialize(d,t,c,tr)==Route::no_grid && !tr.certified);
    // An arbitrarily thin open interval can be nonempty yet miss the grid.
    d.m=4;
    d.l[3]=0.; d.u[3]=0x1p-43;
    tr={};
    assert(graph.initialize(d,t,c,tr)==Route::no_grid && !tr.certified);
    d.rows[3].val[0]=3.;
    assert(graph.initialize(d,t,c,tr)==Route::unsupported);
    d.rows[3]={3,{0,1,2},{2.,-1.,.5}};
    assert(graph.initialize(d,t,c,tr)==Route::unsupported);

    // Complete repair through the wrapper, starting with a failed
    // midpoint search. Zero is strictly feasible and optimal here.
    Problem path{};
    path.n=24; path.m=47;
    for (int i=0; i<path.n; ++i) {
        path.p[i*path.n+i]=1.;
        path.rows[i]={1,{i},{1.}};
        path.l[i]=i ? -.05 : -.025;
        path.u[i]=i ? .65 : .025;
        if (i) {
            int j=path.n+i-1;
            path.rows[j]={2,{i-1,i},{1.,-1.}};
            path.l[j]=-.015; path.u[j]=.015;
        }
    }
    double x[24],y[47];
    Solver solver;
    assert(solver.solve(path,x,y,tr));
    assert(tr.initial==Code::phase && tr.first_passes==128);
    assert(tr.route==Route::recovered && tr.certified && tr.retry_passes==1);
    for (double v:x) assert(v==0.);
    for (double v:y) assert(v==0.);
}
