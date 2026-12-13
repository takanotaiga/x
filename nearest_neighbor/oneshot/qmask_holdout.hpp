#pragma once
#include "qmask_cases.hpp"

namespace xnn::hold {
constexpr std::array<const char*,12> laws={
    "broad","skew30","wideMix","slabPatch",
    "broad","skew30","wideMix","slabPatch",
    "offMix","air","ties","late"
};
constexpr u32 length(u32 g) { return g>=4 && g<8 ? 1310751 : 393251; }
constexpr u64 seed(u32 g,u32 t) { return 10000019ull+131071ull*g+1009ull*t; }

struct Full {
    std::mt19937_64 rng;
    explicit Full(u64 s):rng(s) {}
    i64 u() { return i64(rng()>>34)-(1ll<<29); }
    i32 center() { return i32(3*u()/4); }
    Point uniform() { return {i32(u()),i32(u()),i32(u())}; }
    i32 noise(u32 i) {
        i64 v=0;
        for(int j=0;j<6;++j) v+=u();
        return i32(v/(1ll<<(5+i%4)));
    }
    Point clustered(const std::array<Point,16>& centers) {
        if(rng()%20==0) return uniform();
        const u32 i=u32(rng()%16);
        const auto c=centers[i];
        return {c.x+noise(i),c.y+noise(i),c.z+noise(i)};
    }
    i32 height(i64 x,i64 y) { return i32((x+y)/4+u()/1024); }
};

inline micro::Case fixture(u32 g,u32 t) {
    const auto n=length(g);
    const auto s=seed(g,t);
    const std::string_view law=laws.at(g);
    if(law=="broad" || law=="skew30" || law=="ties" || law=="late")
        return micro::generate(n,law,s);
    micro::Case out;
    out.p.resize(n);
    Full d(s);
    if(law=="wideMix" || law=="offMix") {
        std::array<Point,16> centers;
        for(auto& c:centers) c={d.center(),d.center(),d.center()};
        for(auto& v:out.p) v=d.clustered(centers);
        for(auto& q:out.q) q=law=="offMix"?d.uniform():d.clustered(centers);
    } else {
        if(law!="slabPatch" && law!="air") throw std::logic_error("unknown law");
        for(auto& p:out.p) {
            const auto x=d.u();
            const auto y=d.u();
            p={i32(x),i32(y),d.height(x,y)};
        }
        const i64 a=d.center();
        const i64 b=d.center();
        const i32 lift=law=="air"?(1<<25):0;
        for(auto& q:out.q) {
            const i64 x=a+d.u()/64;
            const i64 y=b+d.u()/64;
            q={i32(x),i32(y),d.height(x,y)+lift};
        }
    }
    return out;
}
} // namespace xnn::hold
