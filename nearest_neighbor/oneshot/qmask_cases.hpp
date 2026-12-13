#pragma once
#include "qmask.hpp"
#include "data.hpp"
// Deterministic in-place generation. Independent call for each seed/law/N.
// No sorting, bounds scan, or data-dependent query selection.
namespace xnn::micro {
struct Case {
    std::vector<Point> p;
    Queries<16> q;
};
inline Case generate(u32 n,std::string_view law,u64 seed) {
    stream::Data d(seed);
    Case f;
    if(law=="ties") {
        // Equal distance 2^28 from the origin, all points on six axes.
        f.p.resize(n);
        for(auto& p:f.p) {
            const i32 a=(d.rng()&1)?1<<28:-(1<<28);
            const auto axis=d.rng()%3;
            p={axis==0?a:0,axis==1?a:0,axis==2?a:0};
        }
        f.q.fill({0,0,0});
    } else if(law=="late") {
        // First 65,536 far-away duplicate sites prevent either refresh
        // from tightening the initial mask before the dense suffix.
        f.p.resize(n);
        for(u32 i=0;i<n;++i) f.p[i]=i<65536?Point{upper,upper,upper}:d.sample("uniform");
        for(auto& a:f.q) a=d.sample("uniform");
    } else {
        f.p=d.generate(n,law=="off"?"clustered":law);
        for(auto& a:f.q) a=d.sample(law=="off"?"uniform":law);
    }
    return f;
}
} // namespace xnn::micro
