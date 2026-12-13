#pragma once
// OPT-IN: every site in every input span must already be finite.
// Use xnn::binary32::nearest instead when this is not guaranteed.
#include "binary32.hpp"

namespace xnn::binary32::trusted {
struct Counts : Stats {
    u64 second=0,third=0; // logical coordinate slots; first always N
    unsigned first_axis=0,second_axis=1;
};
namespace impl {
using namespace xnn::binary32::detail;
template<bool Track>
inline Hit unfiltered(View p,Point q,u32 n,Counts* s) {
    Hit best;
    for(u32 i=0;i<n;++i) {
        auto d=exact(p[i],q);
        if(best.id==none || d<best.d2) best={d,i};
    }
    if constexpr(Track) {s->dyadics+=n;s->second+=n;s->third+=n;}
    return best;
}
#if defined(__AVX512F__) || defined(__AVX2__)
constexpr u32 width=lanes;
#else
constexpr u32 width=8;
#endif
struct Window {
    float lo,hi;
    // Saturate endpoints outside finite binary32. When moving away
    // from zero, add one magnitude ULP unless already saturated.
    static float edge(double x,bool upper) {
        auto mag=floor_bits(std::abs(x));
        const bool neg=std::signbit(x);
        if(neg!=upper && mag<maxfinite) ++mag;
        return std::bit_cast<float>(mag|(neg?0x80000000u:0));
    }
    Window(double q,double r):lo(edge(q-r,false)),hi(edge(q+r,true)) {}
    bool contains(float f) const {return f>=lo && f<=hi;}
    u32 mask(const float* p) const {
#if defined(__AVX512F__)
        auto x=_mm512_loadu_ps(p);
        const auto keep=_mm512_cmp_ps_mask(x,_mm512_set1_ps(lo),_CMP_GE_OQ);
        return _mm512_mask_cmp_ps_mask(keep,x,_mm512_set1_ps(hi),_CMP_LE_OQ);
#elif defined(__AVX2__)
        auto x=_mm256_loadu_ps(p);
        return _mm256_movemask_ps(_mm256_and_ps(
            _mm256_cmp_ps(x,_mm256_set1_ps(lo),_CMP_GE_OQ),
            _mm256_cmp_ps(x,_mm256_set1_ps(hi),_CMP_LE_OQ)));
#else
        u32 m=0;
        for(u32 i=0;i<width;++i) m|=u32(contains(p[i]))<<i;
        return m;
#endif
    }
};
inline void hint(const float* p) {
#if defined(__GNUC__) || defined(__clang__)
    __builtin_prefetch(p);
#else
    (void)p;
#endif
}
inline double radius(double hi) {return std::sqrt(hi)*(1.+0x1p-46);}
struct Order {unsigned a=0,b=1,c=2;};
inline Order choose(const std::array<const float*,3>& cols,const std::array<double,3>& q,double r) {
    unsigned hits[3]{};
    for(int k=0;k<3;++k) {
        const Window w(q[k],r);
        for(u32 i=0;i<64;i+=width) hits[k]+=std::popcount(w.mask(cols[k]+i));
    }
    Order o;
    if(hits[o.a]>hits[o.b]) std::swap(o.a,o.b);
    if(hits[o.b]>hits[o.c]) std::swap(o.b,o.c);
    if(hits[o.a]>hits[o.b]) std::swap(o.a,o.b);
    return o;
}

// Wave=1 also supplies an immediate SIMD or scalar-secondary comparator.
template<bool Track,bool Adaptive=true,u32 Wave=128,u32 Ahead=2048,
         bool ScalarSecond=false,bool Branchless=true>
inline Hit scan(View p,Point q,Counts* s) {
    static_assert(Wave>0 && Wave<=512 && Ahead<=65536);
    const auto n=input(p,q);
    if(!filtered_environment()) return unfiltered<Track>(p,q,n,s);
    Best<Track> best(p,q,s);
    const auto seed=std::min(n,64u);
    u32 i=0;
    for(;i<seed;++i) best.visit(i);
    if constexpr(Track) {s->second+=seed;s->third+=seed;}
    if(i==n) return best.result();
    const std::array<const float*,3> col={p.x.data(),p.y.data(),p.z.data()};
    const std::array<double,3> center={best.center.x,best.center.y,best.center.z};
    const auto o=Adaptive?choose(col,center,radius(best.hi)):Order{};
    if constexpr(Track) {s->first_axis=o.a;s->second_axis=o.b;}
    const float* a=col[o.a];
    const float* b=col[o.b];
    if constexpr(Wave>1) {
        const u32 gap=u32((0-std::uintptr_t(b+i))%64)/sizeof(float);
        const u32 stop=std::min(n,i+gap);
        if constexpr(Track) {s->second+=stop-i;s->third+=stop-i;}
        for(;i<stop;++i) best.visit(i);
    }
    double r=radius(best.hi);
    Window first(center[o.a],r),second(center[o.b],r);
    struct Active {u32 pos,mask;};
    std::array<Active,Wave> queue;
    while(i+width<=n) {
        const u32 stop=i+std::min(Wave,(n-i)/width)*width;
        u32 used=0;
        for(;i<stop;i+=width) {
            if constexpr(Ahead) if(i+Ahead<n) hint(a+i+Ahead);
            const auto m=first.mask(a+i);
            if constexpr(Wave>1 && Branchless) {
                hint(b+(m?i:0)); // empty: already read seed, not the rejected block
                queue[used]={i,m};
                used+=m!=0;
            } else if(m) {
                if constexpr(Wave>1) hint(b+i);
                queue[used++]={i,m};
            }
        }
        const auto old=best.answer.id;
        for(u32 k=0;k<used;++k) {
            const auto pos=queue[k].pos;
            auto mask=queue[k].mask;
            if constexpr(!ScalarSecond) {
                mask&=second.mask(b+pos);
                if constexpr(Track) s->second+=width;
            }
            for(;mask;mask&=mask-1) {
                const auto id=pos+u32(std::countr_zero(mask));
                if constexpr(ScalarSecond) {
                    if constexpr(Track) ++s->second;
                    if(!second.contains(b[id])) continue;
                }
                if constexpr(Track) ++s->third;
                best.visit(id); // evaluate in original XYZ order; no axis reordering error
            }
        }
        if(old!=best.answer.id) {
            r=radius(best.hi);
            first=Window(center[o.a],r);
            second=Window(center[o.b],r);
        }
    }
    if constexpr(Track) {s->second+=n-i;s->third+=n-i;}
    for(;i<n;++i) best.visit(i);
    return best.result();
}
} // namespace impl

// Caller guarantees all site values are finite, including skipped lanes.
// Query validity, shape and size are still checked on every call.
inline Hit nearest_assuming_finite(View p,Point q,Counts* s=nullptr) {
    return s?impl::scan<true>(p,q,s):impl::scan<false>(p,q,nullptr);
}
} // namespace xnn::binary32::trusted
