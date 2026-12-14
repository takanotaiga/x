// Known counterexample and arithmetic/negative checks. No timing here.
#include "objective.hpp"
#include <iomanip>
#include <iostream>
#include <string>

namespace {
using namespace xqp;
using namespace xqp::objective;
void require(bool b, const char* what) {
    if (!b) throw std::runtime_error(what);
}
void pair_laplacian() {
    constexpr int n = 32;
    constexpr double h = 0x1p14, tilt = -0x1p-30;
    Csr p,a;
    Vec q(n,tilt), l(n,-h), u(n,h);
    for (int j = 0; j < n; ++j) {
        if (j%2) { p.col.push_back(j-1); p.val.push_back(-1); }
        p.col.push_back(j); p.val.push_back(1); p.ptr.push_back(int(p.col.size()));
        a.col.push_back(j); a.val.push_back(1); a.ptr.push_back(j+1);
    }
    auto raw = Solver(p,a).solve(q,l,u);
    require(raw.status==Status::solved,"expected stock near-null success");
    auto rejected = inspect(AssumePSD{},p,a,q,l,u,raw);
    require(rejected.stock && rejected.stock->status==Status::solved && rejected.x.empty() &&
            rejected.decision==Decision::uncertified && rejected.reason==Reason::above_budget,
            "small residual must not certify stock objective");
    auto good = solve(AssumePSD{},p,a,q,l,u,0);
    // P is a sum of pair-difference squares. Each linear term has its
    // minimum at h. x=h attains both lower bounds simultaneously.
    require(!good.stock && good.tried_corner && good.decision==Decision::corner_exact &&
            good.x==u && tilt*h*n==-0x1p-11,"analytic optimum");
    double worst=0, f=0;
    for (int i=0;i<n;++i) {
        double d=raw.x[i]-raw.x[i^1];
        worst=std::max(worst,std::abs(d+tilt+raw.y[i]));
        f+=tilt*raw.x[i]+.25*d*d;
    }
    std::cout << std::setprecision(12) << "stock stationarity=" << worst
              << " f=" << f << " gap/(1+|f*|)=" << (f+0x1p-11)/(1+0x1p-11)
              << "; rejected; exact f*=" << -0x1p-11 << '\n';
}
void arithmetic() {
    // For min x on [1,2], candidate 2 has gap 1 and relative error 1/2.
    // Dividing by 1+|f(x)| instead would incorrectly pass tau=0.4.
    Csr p{{0,0},{},{}}, a{{0,1},{0},{1}};
    Result r; r.status=Status::solved; r.x={2}; r.y={0};
    auto test = [&](double t) { return inspect({},p,a,{1},{1},{2},r,t); };
    require(test(.4).reason==Reason::above_budget,"wrong denominator");
    require(test(std::nextafter(.5,0)).reason==Reason::above_budget,"ulp below threshold");
    require(test(.5).decision==Decision::stock_bounded,"inclusive threshold");
    auto cap = inspect<2>({},p,a,{1},{1},{2},r,.5);
    require(cap.reason==Reason::limb_limit && cap.decision==Decision::uncertified &&
            cap.stock && cap.x.empty(),"cap rejection");
    r.x={std::nextafter(2.,inf)};
    require(test(.5).reason==Reason::infeasible_point,"one ulp outside");
    r.x={std::numeric_limits<double>::quiet_NaN()};
    require(test(.5).reason==Reason::invalid_witness,"nonfinite witness");
    bool invalid=false;
    try { (void)test(-1.); } catch(const std::invalid_argument&) { invalid=true; }
    require(invalid,"negative tolerance");
    const double big=std::numeric_limits<double>::max(), small=std::numeric_limits<double>::denorm_min();
    // Both products overflow if evaluated as binary64, then cancel exactly.
    Csr huge{{0,1,3},{0,0,1},{big,-big,big}}, id{{0,1,2},{0,1},{1,1}};
    require(solve({},huge,id,{-small,0},{0,0},{big,big},0).decision==Decision::corner_exact,
            "overflow cancellation and nonzero subnormal tilt");
    r.x={small};
    require(inspect({},p,a,{small},{0},{small},r,0).reason==Reason::above_budget,
            "nonzero gap below binary64 range");
    r.x={0};
    require(inspect({},p,a,{-small},{0},{small},r,0).reason==Reason::above_budget,
            "underflowing descent");
    // Strictly above rounded-up 1/10? The nearest binary64 to 0.1 is
    // larger than 1/10. The first feasible double is not the exact optimum.
    Csr ten{{0,1},{0},{10}};
    r.x={.1};
    require(inspect({},p,ten,{1},{1},{10},r,0).reason==Reason::above_budget,
            "outward lower bound for 1/10");
    r.x={std::nextafter(.1,0.)};
    require(inspect({},p,ten,{1},{1},{10},r,1).reason==Reason::infeasible_point,
            "exact sub-ulp infeasibility");
    Csr three{{0,1},{0},{3}};
    // Stock rounds 1/3 downward on this lower bound. The wrapper can
    // accept the next feasible binary64 after checking the full problem.
    auto projected=solve({},p,three,{1},{1},{3},1e-15);
    require(projected.decision==Decision::projected_bounded && projected.stock &&
            projected.stock->x==Vec{1./3} && projected.x==Vec{std::nextafter(1./3,inf)},
            "singleton rounding repair");
    r.status=Status::primal_infeasible; r.certificate={1};
    require(test(0).reason==Reason::invalid_witness,"bad separation");
    r.status=Status::dual_infeasible; r.certificate={-small};
    require(test(0).reason==Reason::invalid_witness,"bad recession");
    r.status=Status::limit;
    require(test(0).reason==Reason::inconclusive_solver,"limit is not infeasibility");
    require(solve({},p,a,{1},{0},{inf}).reason==Reason::no_cover,"uncovered side");
    std::cout << "negative and arithmetic controls passed\n";
}
}
int main() {
    pair_laplacian();
    arithmetic();
}
