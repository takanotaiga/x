// Untimed analytic and adversarial checks for affine.hpp.
#include "affine.hpp"
#include <array>
#include <iostream>
#include <random>
#include <string>
using namespace xqp;
using affine::Route;
namespace ai=xqp::affine::impl;

static void expect(bool b,const char* what) {
    if (!b) throw std::runtime_error(what);
}
static void row(Csr& a,const Vec& x) {
    for (int i=0;i<int(x.size());++i) if (x[i]) {
        a.col.push_back(i);
        a.val.push_back(x[i]);
    }
    a.ptr.push_back(int(a.val.size()));
}
static Csr mat(std::initializer_list<Vec> input) {
    Csr a;
    for (const auto& x:input) row(a,x);
    return a;
}
static Csr eye(int n) {
    Csr a;
    for (int i=0;i<n;++i) {Vec x(i+1);x[i]=1.;row(a,x);}
    return a;
}
static bool same(const Csr& a,const Csr& b) {
    return a.ptr==b.ptr && a.col==b.col && a.val==b.val;
}
static Result check(const Csr& p,const Csr& a,const Vec& q,const Vec& l,const Vec& u,
                    Route route,Status status=Status::solved,int retained=-1) {
    Csr ps=p,as=a;
    Vec qs=q,ls=l,us=u;
    affine::Report report;
    Result s=affine::solve(p,a,q,l,u,{},&report);
    expect(same(p,ps) && same(a,as) && qs==q && ls==l && us==u,"changed inputs");
    if (report.route!=route || s.status!=status)
        throw std::runtime_error("expected route/status "+std::to_string(int(route))+"/"+
            std::to_string(int(status))+" got "+std::to_string(int(report.route))+"/"+
            std::to_string(int(s.status)));
    expect(retained<0 || report.retained_rows==retained,"retained non-tree rows");
    if (route==Route::bypass || route==Route::refused || route==Route::fallback) {
        auto ref=Solver(p,a).solve(q,l,u);
        expect(ref.status==s.status && ref.x==s.x && ref.y==s.y &&
               ref.certificate==s.certificate,"stale candidate leaked across fallback");
    }
    return s;
}
static Vec linear(const Csr& p,const Csr& a,const Vec& x,const Vec& y) {
    Vec q(x.size());
    p.symmetric_product(x,q);
    for (int i=0;i<a.rows();++i) a.add(i,y[i],q);
    for (double& v:q) v=-v;
    return q;
}
static void compare(const Vec& x,const Vec& ref,double tol) {
    expect(x.size()==ref.size(),"expanded vector shape");
    for (size_t i=0;i<x.size();++i) expect(std::abs(x[i]-ref[i])<=tol,"expanded vector value");
}
static void exact_ray(const Csr& p,const Csr& a,const Vec& q,const Vec& l,const Vec& u,
                      const Result& s) {
    // The analytic ray fixtures below use small dyadics. Independent
    // dense accumulation here is exact on their integer lattice.
    const auto& v=s.certificate;
    double cost=0.;
    Vec residual(p.rows());
    if (s.status==Status::primal_infeasible) {
        expect(v.size()==size_t(a.rows()),"Farkas shape");
        for (int i=0;i<a.rows();++i) if (v[i]) {
            cost+=v[i]*(v[i]>0?u[i]:l[i]);
            a.add(i,v[i],residual);
        }
    } else {
        expect(s.status==Status::dual_infeasible && v.size()==q.size(),"recession shape");
        p.symmetric_product(v,residual);
        for (int i=0;i<p.rows();++i) cost+=q[i]*v[i];
        for (int i=0;i<a.rows();++i) {
            double z=a.dot(i,v);
            expect((l[i]==-inf || z>=0) && (u[i]==inf || z<=0),"wrong direction");
        }
    }
    expect(detail::norm(residual)==0. && std::isfinite(cost) && cost<0.,"invalid ray");
}
static void mixed() {
    auto p=mat({{3},{.25,3},{.5,.25,3},{-.25,0,.125,3},{0,0,0,.25,3},{0,0,.5,0,-.25,3}});
    auto a=mat({{2,1},{0,1,-2},{0,0,0,1,1},{0,0,0,-2},{1,0,-1},{0,1,0,0,2,-1}});
    Vec l{4,0,7,-8,0,-inf},u{4,0,7,-8,0,9},x{1,2,1,4,3,-1},y{1,-1,2,1,-2,.5};
    Vec q=linear(p,a,x,y);
    auto s=check(p,a,q,l,u,Route::reduced,Status::solved,2);
    compare(s.x,x,1e-6);compare(s.y,y,1e-6);
    // A retained cycle equation must not be mistaken for redundancy:
    // the two opposite relationships fix one non-anchored root.
    p=eye(2);a=mat({{1,-1},{1,1}});
    s=check(p,a,{0,0},{0,6},{0,6},Route::reduced,Status::solved,1);
    compare(s.x,{3,3},1e-7);
    // Every coordinate anchored. No zero-dimensional base solver.
    a=mat({{-.5,0},{2,1},{1,-1}});
    s=check(p,a,{3,-1},{-1,1,5},{-1,1,5},Route::fixed);
    compare(s.x,{2,-3},0.);
    compare(s.y,{26,4,0},0.);
    // Independent propagation of lower and upper endpoints and signs.
    a=mat({{1,2},{0,-.5}});
    s=check(p,a,{2,-1},{0,-inf},{0,-1},Route::reduced);
    compare(s.x,{-4,2},1e-7);
    expect(s.y[1]>0.,"upper sign");
}
static void rays() {
    auto prove=[](const Csr& p,const Csr& a,const Vec& q,const Vec& l,const Vec& u,bool recession=false) {
        auto s=check(p,a,q,l,u,recession?Route::recession:Route::farkas,
                     recession?Status::dual_infeasible:Status::primal_infeasible);
        exact_ray(p,a,q,l,u,s);
    };
    prove(eye(3),mat({{1,1},{0,1,-2},{1,0,2}}),Vec(3),{1,0,1+0x1p-40},{1,0,1+0x1p-40});
    prove(eye(2),mat({{1,0},{1,1},{0,2}}),Vec(2),{1,4,5},{1,4,5});
    prove(eye(2),mat({{1,0},{1,1},{2,2}}),Vec(2),{2,3,-inf},{2,3,5});
    prove(eye(3),mat({{1,0,1},{0,.5},{0,-1}}),Vec(3),{0,1,0},{0,inf,inf});
    prove(eye(2),mat({{1,0},{0,0}}),Vec(2),{5,1},{5,inf});
    auto p=mat({{1},{1,1}});
    prove(p,mat({{1,1},{1,-1}}),{-1,1},{1,0},{1,inf},true);
    prove(p,mat({{1,1}}),{1,-1},{1},{1},true);
}
static void refusals() {
    auto p=eye(2);
    check(p,mat({{1,-3}}),Vec(2),{0},{0},Route::bypass);
    check(p,mat({{1,1}}),Vec(2),{-1},{1},Route::bypass);
    // The exact contracted objective 1 + 2^-60 cannot be stored.
    check(p,mat({{1,-1}}),{1,0x1p-60},{0},{0},Route::refused);
    // A shifted endpoint would lose a low bit.
    check(p,mat({{1,0},{1,1}}),Vec(2),{0x1p-60,-inf},{0x1p-60,1},Route::refused);
    check(p,mat({{1,0},{1,1}}),Vec(2),{0x1p-320,-inf},{0x1p-320,1},Route::refused);
    // .1 is itself an input binary64 value. Its square needs more than
    // 53 significant bits and cannot be used as a lossless row offset.
    check(p,mat({{1,0},{.1,1}}),Vec(2),{.1,-inf},{.1,2},Route::refused);
    // One eligible forest row and an unsupported equality. The latter
    // must remain a constraint, not an excuse to discard the component.
    auto s0=check(p,mat({{1,1},{1,-3}}),Vec(2),{1,-3},{1,-3},Route::reduced,
                  Status::solved,1);
    compare(s0.x,{0,1},1e-6);
    // Every extra eligible row is a duplicate: actual rank gain is too small.
    check(eye(12),mat({{1},{1},{1}}),Vec(12),Vec(3),Vec(3),Route::refused);
    for (int n:{8,35}) {
        Csr a;
        for (int j=1;j<n;++j) {
            Vec v(j+1);
            v[j-1]=1.;v[j]=n==8?-4.:-1.;row(a,v);
        }
        check(eye(n),a,Vec(n),Vec(n-1),Vec(n-1),Route::refused);
    }
    int caught=0;
    for (int i=0;i<4;++i) {
        auto a=mat({{1,-1}});
        Vec q(2),lo{1},hi{1};
        if (i==0) a.val[0]=inf;
        if (i==1) lo[0]=std::numeric_limits<double>::quiet_NaN();
        if (i==2) q[0]=inf;
        if (i==3) lo[0]=hi[0]=-inf;
        try { (void)affine::solve(p,a,q,lo,hi); }
        catch (const std::invalid_argument&) {++caught;}
    }
    expect(caught==4,"nonfinite input");
    // Huge equality multipliers can make an exactly feasible dual recovery
    // unrepresentable. The provisional solution must not escape the guard.
    auto fixed=mat({{1,0},{0,1}});
    affine::Report report;
    auto s=affine::solve(p,fixed,{0x1p60,0},{1,0},{1,0},{},&report);
    auto ref=Solver(p,fixed).solve({0x1p60,0},{1,0},{1,0});
    expect(report.route==Route::fallback && ref.y==s.y && ref.x==s.x &&
           s.status!=Status::solved && s.certificate.empty(),"stationarity-triggered fallback");
}
static void adversarial() {
    auto a=mat({{0x1p80,1,-0x1p80}});
    Result s;
    s.status=Status::solved;s.x={1,1,1};s.y={0};
    expect(!ai::verify(eye(3),a,{-1,-1,-1},{-inf},{0},s,1e-6),"hidden primal violation");
    s.status=Status::dual_infeasible;s.certificate={1,1,1};
    expect(!ai::verify(mat({{},{},{}}),a,{-1,-1,-1},{-inf},{0},s,1e-6),"false recession");
    s.status=Status::primal_infeasible;
    expect(!ai::verify(eye(1),mat({{0x1p80},{1},{-0x1p80}}),{0},
           {-inf,-inf,-inf},{0,-1,0},s,1e-6),"false Farkas cancellation");
    s.status=Status::solved;s.x={0};s.y={-1};
    expect(!ai::verify(eye(1),mat({{1}}),{1},{-inf},{0},s,1e-6),"absent lower sign");
    s.y={0x1p32};
    expect(!ai::verify(eye(1),mat({{1}}),{-0x1p32},{-1},{0x1p-32},s,1e-6),
           "signed complementarity");
    s.y={0};
    expect(!ai::verify(eye(1),mat({{0x1p-40}}),{0},{0x1p-40},{0x1p-40},s,1e-6),
           "scale-sensitive primal");
}
static void planted() {
    std::mt19937 rng(6523);
    for (int trial=0;trial<40;++trial) {
        constexpr int n=12;
        Csr p,a;
        Vec x(n),y(n/2+1),b;
        auto val=[&](){return (int(rng()%17)-8)/8.;};
        for (int i=0;i<n;++i) {
            Vec v(i+1);
            for (int j=0;j<i;++j) v[j]=val()/8;
            v[i]=2.;
            row(p,v); x[i]=val();
        }
        for (int i=0;i<n/2;++i) {
            Vec v(n);
            v[i]=(rng()%2?1.:-1.)*std::ldexp(1.,int(rng()%3)-1);
            v[i+n/2]=rng()%2?1.:-1.;
            row(a,v);b.push_back(a.dot(i,x));y[i]=val();
        }
        row(a,{1,-1,.5,.5,-1});
        double z=a.dot(n/2,x);
        Vec l=b,u=b;
        l.push_back(z-2);u.push_back(z+2);
        auto s=check(p,a,linear(p,a,x,y),l,u,Route::reduced);
        compare(s.x,x,1e-6); compare(s.y,y,1e-6);
    }
}
int main() {
    expect(ai::supported_fp(),"requires round-to-nearest IEEE binary64");
    mixed();rays();refusals();adversarial();planted();
    std::cout<<"affine: 40 planted, mixed cycles/anchors, 7 exact rays, "
                "fallback and adversarial checks passed\n";
}
