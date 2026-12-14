#include "wide.hpp"
#include <cassert>
#include <iostream>

namespace {
using namespace xqp;
namespace w=xqp::wide;
Csr diag(const Vec& a) {
    Csr m;
    for (int i=0; i<int(a.size()); ++i) {
        if (a[i]) {
            m.col.push_back(i);
            m.val.push_back(a[i]);
        }
        m.ptr.push_back(int(m.val.size()));
    }
    return m;
}

void first() {
    auto a=diag({1.}), p=diag({0.});
    w::Trace t;
    // Zero curvature and x = 1/3; nonzero pivot through active constraint.
    auto v=w::detail::recover(p,diag({3.}),{2.},{1.},{1.},{1},t);
    assert(v && w::verify({},p,diag({3.}),{2.},{1.},{1.},*v));
    v->x[0].limb[0]^=1;
    assert(!w::verify({},p,diag({3.}),{2.},{1.},{1.},*v));
    // Unconstrained point violates a row. An active upper endpoint on
    // the same input may be valid, a lower endpoint is not.
    t={};
    auto h=diag({1.});
    assert(!w::detail::recover(h,a,{-3.},{0.},{2.},{0},t));
    assert(!w::detail::recover(h,a,{-3.},{0.},{2.},{-1},t));
    assert(!w::detail::recover(h,a,{-3.},{0.},{inf},{1},t));
    assert(t.wrong_face==3);
    auto z=w::detail::recover(h,a,{-3.},{0.},{2.},{1},t);
    assert(z && w::verify({},h,a,{-3.},{0.},{2.},*z));
    assert(!w::verify({},h,a,{-3.},{0.},{inf},*z));
    z->y[0].negative=true;
    assert(!w::verify({},h,a,{-3.},{0.},{2.},*z));
    z->denominator.clear();
    assert(!w::verify({},h,a,{-3.},{0.},{2.},*z));

    t={};
    // First y column starts with a zero, forcing a row exchange.
    auto b=Csr{{0,1},{1},{1.}};
    auto swapped=w::detail::recover(diag({1.,1.}),b,{-1.,-4.},{2.},{2.},{1},t);
    assert(swapped && t.swaps>0 && w::verify({},diag({1.,1.}),b,{-1.,-4.},{2.},{2.},*swapped));
}

void pivots() {
    auto& primes=w::detail::primes();
    w::Trace t;
    auto h=diag({double(primes[0])});
    auto v=w::detail::recover(h,{},{1.},{},{},{},t);
    assert(v && w::verify({},h,{},{1.},{},{},*v));
    assert(t.bad_pivots==1 && t.images>=2);
    t={};
    auto k=diag({double(primes[0]),double(primes[1]),double(primes[2])});
    assert(!w::detail::recover(k,{},{1.,1.,1.},{},{},{},t));
    assert(t.singular==1 && t.images==3); // invertible but deliberately unlucky
    t={};
    auto a=Csr{{0,1,2},{1,1},{1.,2.}};
    assert(!w::detail::recover(diag({1.,1.}),a,{0.,0.},{1.,2.},{1.,2.},{1,1},t));
    assert(t.singular==1 && t.bad_pivots==3);
    t={};
    auto p=diag(Vec(12,1.));
    assert(!w::detail::recover(p,{},Vec(12,0x1p-700),{},{},{},t));
    assert(t.capped==1 && t.images==w::prime_limit);
    t={};
    auto large=w::detail::recover(p,{},Vec(12,0x1p-450),{},{},{},t);
    assert(large && large->denominator.size()>160 &&
           w::verify({},p,{},Vec(12,0x1p-450),{},{},*large));
}

void statuses() {
    auto r=w::solve({},diag(Vec(97,1)),{},Vec(97),{},{});
    assert(!r.stock && !r.witness);
    Csr a;
    a.ptr.resize(2050);
    assert(!w::solve({},diag({1.}),a,{1.},Vec(2049,-1.),Vec(2049,1.)).stock);
    assert(!w::solve({},diag({0.}),{}, {-1.},{},{}).witness);
    Csr b{{0,1,2},{0,0},{1.,1.}};
    assert(!w::solve({},diag({1.}),b,{1.},{-inf,2.},{0.,inf}).witness);
}
}
int main() {
    first(); pivots(); statuses();
    std::cout<<"wide exact smoke OK\n";
}
