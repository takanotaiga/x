#pragma once
// Same trusted input contract for every direct comparator. Reuse only
// numeric primitives, not checked entry points or validation passes.
#include "trusted32.hpp"
#include "binary32_controls.hpp"
namespace xnn::binary32::trusted::controls {
using namespace xnn::binary32::detail;
template<bool Track,bool Partial>
inline Hit branch(View p,Point q,Counts* s) {
    const u32 n=input(p,q);
    if(!filtered_environment()) return impl::unfiltered<Track>(p,q,n,s);
    Best<Track> best(p,q,s);
    for(u32 i=0;i<n;++i) {
        double sum=sq(double(p.x[i])-best.center.x);
        if constexpr(Partial) if(sum>best.hi) continue;
        if constexpr(Track) ++s->second;
        sum+=sq(double(p.y[i])-best.center.y);
        if constexpr(Partial) if(sum>best.hi) continue;
        if constexpr(Track) {++s->third;++s->estimates;}
        best.offer(i,sum+sq(double(p.z[i])-best.center.z));
    }
    return best.result();
}
#if defined(__AVX512F__) || defined(__AVX2__)
namespace wide=xnn::binary32::controls::wide;
using Tight=xnn::binary32::controls::Tight;
template<bool Track,u32 Ahead>
inline Hit simd(View p,Point q,Counts* s) {
    const u32 n=input(p,q);
    if(!filtered_environment()) return impl::unfiltered<Track>(p,q,n,s);
    Best<Track> best(p,q,s);
    if constexpr(Track) {s->estimates+=n;s->second+=n;s->third+=n;}
    u32 i=0;
    for(;i+wide::count<=n;i+=wide::count) {
#if defined(__GNUC__) || defined(__clang__)
        if constexpr(Ahead) if(i+Ahead<n && (i%16)==0) {
            __builtin_prefetch(p.x.data()+i+Ahead);
            __builtin_prefetch(p.y.data()+i+Ahead);
            __builtin_prefetch(p.z.data()+i+Ahead);
        }
#endif
        const auto x=wide::read(p.x.data()+i),y=wide::read(p.y.data()+i),z=wide::read(p.z.data()+i);
        auto sum=wide::plus(wide::sqd(x,best.center.x),wide::sqd(y,best.center.y));
        auto d=wide::plus(sum,wide::sqd(z,best.center.z));
        auto mask=wide::keep(d,best.hi);
        if(!mask) continue;
        auto values=std::bit_cast<std::array<double,wide::count>>(d);
        do {
            const u32 lane=std::countr_zero(mask);
            best.offer(i+lane,values[lane]);
            mask&=mask-1;
        } while(mask);
    }
    for(;i<n;++i) {
        best.offer(i,estimate(p[i],best.center));
    }
    return best.result();
}

template<bool Track,u32 Ahead>
inline Hit cube(View p,Point q,Counts* s) {
    const u32 n=input(p,q);
    if(!filtered_environment()) return impl::unfiltered<Track>(p,q,n,s);
    Best<Track> best(p,q,s);
    if constexpr(Track) {s->second+=n;s->third+=n;}
    u32 i=0;
    for(;i<std::min(n,32u);++i) {best.visit(i);}
    if(i==n) return best.result();
    auto ranges=[&](){
        const double r=std::sqrt(best.hi)*(1.+0x1p-46);
        return std::array<Tight,3>{Tight(best.center.x,r),Tight(best.center.y,r),Tight(best.center.z,r)};
    };
    auto box=ranges();
    for(;i+lanes<=n;i+=lanes) {
#if defined(__GNUC__) || defined(__clang__)
        if constexpr(Ahead) if(i+Ahead<n) {
            __builtin_prefetch(p.x.data()+i+Ahead);
            __builtin_prefetch(p.y.data()+i+Ahead);
            __builtin_prefetch(p.z.data()+i+Ahead);
        }
#endif
        const auto x=load(p.x.data()+i),y=load(p.y.data()+i),z=load(p.z.data()+i);
        auto mask=box[0].test(x)&box[1].test(y)&box[2].test(z);
        const auto before=best.answer.id;
        while(mask) {
            best.visit(i+u32(std::countr_zero(mask)));
            mask&=mask-1;
        }
        if(best.answer.id!=before) box=ranges();
    }
    for(;i<n;++i) {best.visit(i);}
    return best.result();
}
#endif
} // namespace xnn::binary32::trusted::controls
