#pragma once
// Future-only, deterministic generator. Never invoked by the work tests.
#include "qmask_holdout.hpp"

namespace xnn::guard_proposal {
constexpr std::array<const char*,12> laws={
    "broad","skew30","wideMix","slabPatch",
    "broad","skew30","wideMix","slabPatch",
    "ties","late","burst","denseEnd"
};
constexpr u32 length(u32 g) { return g>=4 && g<8 ? 1048591 : 327683; }
constexpr u64 seed(u32 g,u32 t) { return 30000023ull+262147ull*g+2027ull*t; }

inline micro::Case fixture(u32 g,u32 t) {
    const auto n=length(g);
    const auto s=seed(g,t);
    const std::string_view law=laws.at(g);
    if(law=="broad" || law=="skew30" || law=="ties" || law=="late")
        return micro::generate(n,law,s);
    if(law=="burst" || law=="denseEnd") {
        auto out=micro::generate(n,"broad",s);
        out.q.fill({});
        if(law=="burst") std::fill_n(out.p.begin()+8192,80,Point{});
        else std::fill(out.p.begin()+65536,out.p.end(),Point{});
        return out;
    }
    micro::Case out;
    out.p.resize(n);
    hold::Full d(s);
    if(law=="wideMix") {
        std::array<Point,16> centers;
        for(auto& c:centers) c={d.center(),d.center(),d.center()};
        for(auto& p:out.p) p=d.clustered(centers);
        for(auto& q:out.q) q=d.clustered(centers);
    } else {
        if(law!="slabPatch") throw std::logic_error("unknown law");
        for(auto& p:out.p) {
            const auto x=d.u();
            const auto y=d.u();
            p={i32(x),i32(y),d.height(x,y)};
        }
        const i64 a=d.center();
        const i64 b=d.center();
        for(auto& q:out.q) {
            const i64 x=a+d.u()/64;
            const i64 y=b+d.u()/64;
            q={i32(x),i32(y),d.height(x,y)};
        }
    }
    return out;
}
} // namespace xnn::guard_proposal
