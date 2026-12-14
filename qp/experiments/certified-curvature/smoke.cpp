#include "curvature.hpp"
#include <iostream>

namespace {
using namespace xqp;
using namespace xqp::curvature;
void require(bool b, const char* msg) {
    if (!b) throw std::runtime_error(msg);
}
void curvature_checks() {
    Csr indefinite{{0,1,3},{0,0,1},{1,2,1}};
    Csr singular{{0,1,3},{0,0,1},{1,1,1}};
    Csr zero{{0,0},{},{}};
    for (const auto& p : {indefinite,singular,zero}) {
        require(!Prepared(p).valid(),"invalid curvature");
        require(!verify_factor(p,Proof{1e-30,{}}),"spurious lower bound");
        require(solve(p,Csr{},Vec(p.rows()),{},{}).decision==Decision::no_curvature,
                "must not run stock");
    }
    bool invalid = false;
    try { (void)Prepared(Csr{{0,1},{0},{-1}}); }
    catch (const std::invalid_argument&) { invalid = true; }
    require(invalid,"negative diagonal");
    Csr p{{0,1,3},{0,0,1},{1,.5,1}};
    require(!verify_factor(p,{0,{}}),"zero shift");
    require(!verify_factor(p,{-1,{}}),"negative shift");
    require(!verify_factor(p,{inf,{}}),"unbounded shift");
    require(!verify_factor(p,{std::numeric_limits<double>::quiet_NaN(),{}}),"nan");
    require(!verify_factor(p,{1,{}}),"wrong curvature");
    require(!verify_factor(p,{.25,{1}}),"factor shape");
    require(!verify_factor(p,{.25,{0,1,0,0}}),"not triangular");
    require(!verify_factor(p,{.25,{1<<27,0,0,0}}),"oversized factor");
    require(!verify_factor(p,{.25,{1<<21,0,0,0}}),"large fake factor");
    Csr dense{{0,1,3,6},{0,0,1,0,1,2},{1,.75,1,.75,.75,1}};
    auto proof = Prepared(dense).proof();
    require(!proof.factor.empty() && verify_factor(dense,proof),"dense factor");
    proof.delta=2.;
    require(!verify_factor(dense,proof),"wrong shift");
    Csr huge{{0,1,2},{0,1},{std::numeric_limits<double>::denorm_min(),0x1p1023}};
    require(Prepared(huge).valid(),"binary exponent extremes");
}
void gap_checks() {
    Csr p{{0,1},{0},{1}}, a{{0,1},{0},{3}}, empty;
    Prepared plan(p);
    p.val[0]=0;
    require(plan.valid() && !Prepared(p).valid(),"snapshot");
    require(plan.check(a,{0},{1},{1},{1./3},{0})==Decision::infeasible_point,
            "rounded multiplication hid a bound violation");
    require(plan.check(a,{0},{0},{inf},{0},{1})==Decision::invalid_point,
            "bad endpoint");
    require(plan.check(a,{0},{0},{inf},{inf},{0})==Decision::invalid_point,
            "bad primal");
    require(plan.check(empty,{0},{},{},{0},{},0)==Decision::certified,"zero tolerance");
    // x=1: g=1, minimum 0. delta=2^-8, interval contains zero. Upper
    // bound on normalized gap is 128, not 128/(1+f(x)).
    auto test=[&](double tau) {return plan.check(empty,{0},{},{},{1},{},tau);};
    require(test(128)==Decision::certified,"inclusive gap");
    require(test(std::nextafter(128.,0.))==Decision::above_budget,"one ULP below");
    require(plan.check(empty,{0},{},{},{std::numeric_limits<double>::denorm_min()},{},0)
            ==Decision::above_budget,"squared subnormal");
    bool bad=false;
    try { (void)test(-1); } catch (const std::invalid_argument&) { bad=true; }
    require(bad,"negative tolerance");
}
void flat_case() {
    constexpr int n=32;
    Csr p,a;
    for (int i=0;i<n;++i) {
        if (i%2) { p.col.push_back(i-1); p.val.push_back(-1); }
        p.col.push_back(i); p.val.push_back(1); p.ptr.push_back(int(p.val.size()));
        a.col.push_back(i); a.val.push_back(1); a.ptr.push_back(i+1);
    }
    auto r=solve(p,a,Vec(n,-0x1p-30),Vec(n,-0x1p14),Vec(n,0x1p14));
    require(r.decision==Decision::no_curvature && r.x.empty(),"original singular counterexample");
}
}
int main() {
    curvature_checks(); gap_checks(); flat_case();
    std::cout << "curvature smoke OK\n";
}
