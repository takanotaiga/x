#include "face.hpp"
#include <iostream>

namespace {
using namespace xqp;
using namespace xqp::face;
void require(bool value, const char* msg) {
    if (!value) throw std::runtime_error(msg);
}
void simple() {
    Csr p{{0,1},{0},{1}}, a{{0,1},{0},{3}};
    auto r = solve({},p,a,{0},{1},{1},0);
    require(r.base.decision == objective::Decision::uncertified && r.rescue &&
            r.attempts == 1,"3x=1");
    Witness z{{{1,3,0}},{{-1,9,0}}};
    auto check = [&](const Witness& w) { return verify({},p,a,{0},{1},{1},w); };
    require(check(z),"exact thirds");
    auto v = z;
    v.x[0].numerator = 2;
    require(!check(v),"equality");
    v = z;
    v.y[0].numerator = 1;
    require(!check(v),"stationarity");
    v = z;
    v.y.clear();
    require(!check(v),"dimensions");
    v = z;
    v.x[0].denominator = 0;
    require(!check(v),"zero denominator");
    v = z;
    v.x[0].numerator = std::numeric_limits<int>::min();
    require(!check(v),"numerator overflow");
    v = z;
    v.x[0].exponent = 1024;
    require(!check(v),"exponent overflow");
    v = z;
    v.x[0].exponent = -1075;
    require(!check(v),"exponent underflow");
    require(!verify({},p,a,{0},{0},{1},z),"wrong sign at upper bound");
    require(!verify({},p,a,{0},{-inf},{1},z),"absent endpoint");
    require(!verify({},p,a,{0},{1},{1},Witness{{{1,500000003,0}},{{1,500000009,0}}}),
            "oversized denominator");
    Csr b{{0,1,2},{0,0},{3,1}};
    require(!verify({},p,b,{0},{1,0},{1,.25},Witness{{{1,3,0}},{{-1,9,0},{}}}),
            "inactive inequality");
    bool failed = false;
    try { (void)verify({},p,a,{0},{1},{0},z); }
    catch (const std::invalid_argument&) { failed = true; }
    require(failed,"invalid bounds");
}
void extremes() {
    Csr p{{0,1},{0},{1}}, a{{0,1},{0},{1}};
    auto min = std::numeric_limits<double>::denorm_min();
    auto max = std::ldexp(1.,1023);
    require(verify({},p,a,{-min},{min},{inf},Witness{{{1,1,-1074}},{{}}}),"subnormal");
    require(!verify({},p,a,{0},{min},{inf},Witness{{{1,1,-1074}},{{}}}),"tiny tilt");
    require(verify({},p,a,{-max},{max},{inf},Witness{{{1,1,1023}},{{}}}),"huge");
    constexpr int n = 65;
    Csr big;
    for (int j = 0; j < n; ++j) {
        big.ptr.push_back(j+1); big.col.push_back(j); big.val.push_back(1);
    }
    auto r = solve({},big,big,Vec(n),Vec(n,-1),Vec(n,inf));
    require(!r.attempts && !r.rescue && r.base.reason == objective::Reason::no_cover,
            "dimension cap");
}
void prior() {
    Csr p,a;
    constexpr int n=32;
    for (int i=0; i<n; ++i) {
        if (i%2) { p.col.push_back(i-1); p.val.push_back(-1); }
        p.col.push_back(i); p.val.push_back(1); p.ptr.push_back(int(p.val.size()));
        a.col.push_back(i); a.val.push_back(1); a.ptr.push_back(i+1);
    }
    auto r=solve({},p,a,Vec(n,-0x1p-30),Vec(n,-0x1p14),Vec(n,0x1p14));
    require(!r.attempts && !r.rescue && r.base.x==Vec(n,0x1p14) &&
            r.base.decision==objective::Decision::corner_exact,"old pair counterexample");
}
}
int main() {
    simple(); extremes(); prior();
    std::cout << "face smoke OK\n";
}
