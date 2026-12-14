// Untimed regression and falsification cases. Not additional timing cells.
#include "trial.hpp"
#include <iostream>

namespace {
using namespace xqp;
constexpr int n=32;

void require(bool ok,const char* message) {
    if(!ok) throw std::runtime_error(message);
}
template<class F> void bad(F call) {
    try { call(); }
    catch (const std::invalid_argument&) { return; }
    throw std::runtime_error("invalid input accepted");
}
void row(Csr& a,std::initializer_list<std::pair<int,double>> values) {
    for(auto [j,t]:values) { a.col.push_back(j); a.val.push_back(t); }
    a.ptr.push_back(int(a.val.size()));
}
Csr identity(double d) {
    Csr p;
    for(int i=0;i<n;++i) row(p,{{i,d}});
    return p;
}
Csr pairs() {
    Csr p;
    for(int i=0;i<n;i+=2) {
        row(p,{{i,1.}}); row(p,{{i,-1.},{i+1,1.}});
    }
    return p;
}
void compare(const Result& s,const Result& t) {
    require(s.status==t.status && s.x==t.x && s.y==t.y &&
            s.certificate==t.certificate && s.factorizations==t.factorizations,
            "cold delegate differed from stock");
}
void close(const Vec& got,const Vec& want) {
    require(got.size()==want.size(),"wrong result dimension");
    for(size_t i=0;i<got.size();++i)
        require(std::abs(got[i]-want[i])<1e-7,"incorrect component");
}
Options options() {
    Options o; o.abs_tol=o.rel_tol=1e-8; return o;
}

void signed_faces() {
    Csr p=identity(2.),a;
    row(a,{{0,1.},{1,1.}}); row(a,{{2,1.},{3,-1.}});
    row(a,{{4,1.},{5,.5}}); row(a,{{6,1.}}); row(a,{{7,-1.}});
    row(a,{{8,1.},{10,.5}});
    Vec q(n),l{-inf,.5,.25,-1.,-1.,-inf},u{1.,inf,.25,1.,inf,inf};
    q[0]=q[1]=-2.; q[6]=-4.; q[7]=-3.; q[8]=-1.5;
    Vec x(n),y{1.,-.5,-.4,2.,-1.,0.};
    x[0]=x[1]=.5; x[2]=.25; x[3]=-.25; x[4]=.2; x[5]=.1;
    x[6]=x[7]=1.; x[8]=.75;
    trial::Solver solver(p,a,options());
    Result s=solver.solve(q,l,u);
    require(s.status==Status::solved && solver.stats.accepted &&
            !solver.stats.reused && !s.factorizations,"cold signed contacts");
    close(s.x,x); close(s.y,y);
    q[0]=q[1]=-1.; u[0]=.75; x[0]=x[1]=.375; y[0]=.25;
    l[2]=-inf; x[4]=x[5]=y[2]=0.;
    s=solver.solve(q,l,u);
    require(s.status==Status::solved && solver.stats.accepted &&
            solver.stats.reused,"changed q and equality");
    close(s.x,x); close(s.y,y);
    Vec invalid=q; invalid[1]=std::numeric_limits<double>::quiet_NaN();
    bad([&]{solver.solve(invalid,l,u);});
    bad([&]{solver.solve(q,u,l);});
    bad([&]{solver.solve(q,{},u);});
    auto broken=p; broken.val[0]=-1.;
    bad([&]{trial::Solver broken_solver(broken,a);});
    broken=a; broken.col[1]=0;
    bad([&]{trial::Solver broken_solver(p,broken);});
}

void rank_and_cover() {
    auto p=pairs(),a=identity(1.);
    Vec l(n,-1.),u(n,1.),q(n);
    q[0]=-1.; q[1]=1.;
    trial::Solver solver(p,a,options());
    Result s=solver.solve(q,l,u);
    require(s.status==Status::solved && solver.stats.accepted &&
            solver.stats.gradient_products>0 && !s.factorizations,"rank deficient accepted");
    require(std::abs(s.x[0]-s.x[1]-1.)<1e-7,"wrong difference");
    l[0]=-inf;
    s=solver.solve(q,l,u);
    require(!solver.stats.attempted && !solver.stats.accepted,"missing finite cover");
    compare(s,Solver(p,a,options()).solve(q,l,u));
    l[0]=-1.;
    s=solver.solve(q,l,u);
    require(solver.stats.accepted && !solver.stats.reused,"stale trial after bypass");
}

void certificates() {
    Csr a; row(a,{{0,1.},{1,-1.}}); row(a,{{0,1.},{1,-1.}});
    auto p=identity(1.);
    Vec q(n),l{1.,1.+0x1p-40},u=l;
    trial::Solver solver(p,a,options());
    Result s=solver.solve(q,l,u);
    require(!solver.stats.attempted && s.status==Status::primal_infeasible &&
            s.certificate==Vec{1.,-1.},"duplicate equality certificate");
    // The rows are identical, so A'v=0 exactly; signed support is -2^-40.
    compare(s,Solver(p,a,options()).solve(q,l,u));
    l={-inf,1.}; u={-1.,inf};
    trial::Solver intervals(p,a,options());
    s=intervals.solve(q,l,u);
    require(intervals.stats.fallback && !intervals.stats.accepted,
            "inconsistent rows must not pass posterior audit");
    compare(s,Solver(p,a,options()).solve(q,l,u));
    require(s.status==Status::primal_infeasible && s.certificate.size()==2 &&
            s.certificate[0]>0. && s.certificate[0]==-s.certificate[1],
            "inconsistent intervals certificate");
    p.val.back()=0.; a=identity(1.); l.assign(n,-1.); u.assign(n,1.);
    u.back()=inf; q.back()=-1.;
    trial::Solver recession(p,a,options());
    s=recession.solve(q,l,u);
    Vec d(n); d.back()=1.;
    require(!recession.stats.attempted && s.status==Status::dual_infeasible &&
            s.certificate==d,"recession direction"); // 0 feasible, Pd=0, q'd=-1.
    compare(s,Solver(p,a,options()).solve(q,l,u));
}

void limits() {
    auto p=identity(2.);
    Csr a; row(a,{{0,1.},{1,1.}}); row(a,{{1,1.},{2,-1.}});
    Vec l{1.,2.},u=l,q(n);
    for(int test=0;test<5;++test) {
        auto opt=options();
        if(test==0) opt.max_admm=1;   // one sweep cannot resolve shared column
        if(test==1) opt.max_profile=0;
        if(test==2) opt.max_newton=0;
        auto b=a;
        if(test==3) b.val[0]=0x1p-30;
        if(test==4) q.back()=0x1p17;
        trial::Solver solver(p,b,opt);
        Result s=solver.solve(q,l,u);
        require(!solver.stats.accepted && solver.stats.fallback==(test==0),
                "wrong fallback/bypass");
        compare(s,Solver(p,b,opt).solve(q,l,u));
    }
}

// Diagnostic, not a success condition: a small residual need not imply
// a small objective error along a flat but bounded direction.
void flat_counterexample() {
    auto p=pairs(),a=identity(1.);
    Vec q(n,-0x1p-30),l(n,-0x1p14),u(n,0x1p14);
    const long double optimum=-0x1p-11L; // all x_j = 16384, Px=0.
    trial::Solver solver(p,a,options());
    auto s=solver.solve(q,l,u);
    require(s.status==Status::solved && solver.stats.accepted,"counterexample changed");
    long double obj=0.,max_station=0.;
    for(int i=0;i<n;++i) {
        long double d=static_cast<long double>(s.x[i])-s.x[i^1];
        obj+=q[i]*s.x[i]+.25L*d*d;
        max_station=std::max(max_station,std::abs(d+q[i]+s.y[i]));
        require(l[i]<=s.x[i] && s.x[i]<=u[i] && s.y[i]==0.,"unexpected face");
    }
    long double gap=std::abs(obj-optimum)/(1+std::abs(optimum));
    std::cout<<"counterexample: stationarity="<<max_station
             <<" normalized objective gap="<<gap<<'\n';
    require(max_station<=1e-8L && gap>1e-6L,"counterexample not reproduced");
}
}
int main() {
    signed_faces(); rank_and_cover(); certificates(); limits();
    std::cout<<"signed contacts, reuse, validation, rank, certificates and delegation OK\n";
    flat_counterexample();
}
