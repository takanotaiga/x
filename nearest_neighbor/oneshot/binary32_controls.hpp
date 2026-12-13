#pragma once
// Same-layout controls for binary32.hpp. Every solver validates all sites.
#include "binary32.hpp"

namespace xnn::binary32::controls {
using namespace detail;
template<bool Track,bool Partial>
inline Hit branch(View p,Point q,Stats* s) {
    const u32 n=input(p,q);
    if(!filtered_environment()) return exact_scan<Track>(p,q,n,s);
    Best<Track> best(p,q,s);
    for(u32 i=0;i<n;++i) {
        auto a=p[i];
        validate(a);
        double sum=sq(widen(a.x)-best.center.x);
        if constexpr(Partial) if(sum>best.hi) continue;
        sum+=sq(widen(a.y)-best.center.y);
        if constexpr(Partial) if(sum>best.hi) continue;
        if constexpr(Track) ++s->estimates;
        best.offer(i,sum+sq(widen(a.z)-best.center.z));
    }
    return best.result();
}

#if defined(__AVX512F__) || defined(__AVX2__)
namespace wide {
#if defined(__AVX512F__)
using D=__m512d;
using F=__m256;
using U=__m256i;
constexpr u32 count=8;
inline F read(const float* p){return _mm256_loadu_ps(p);}
inline U absbits(F f){return _mm256_and_si256(_mm256_castps_si256(f),_mm256_set1_epi32(magnitude));}
inline U vmax(U x,U y){return _mm256_max_epu32(x,y);}
inline bool malformed(U x) {
    return _mm256_movemask_ps(_mm256_castsi256_ps(
        _mm256_cmpgt_epi32(x,_mm256_set1_epi32(maxfinite))))!=0;
}
inline D sqd(F f,double q) {
    auto x=_mm512_sub_pd(_mm512_maskz_cvtps_pd(0xff,f),_mm512_set1_pd(q));
    return _mm512_mul_pd(x,x);
}
inline D plus(D x,D y){return _mm512_add_pd(x,y);}
inline u32 keep(D x,double b){return _mm512_cmp_pd_mask(x,_mm512_set1_pd(b),_CMP_LE_OQ);}
#else
using D=__m256d;
using F=__m128;
using U=__m128i;
constexpr u32 count=4;
inline F read(const float* p){return _mm_loadu_ps(p);}
inline U absbits(F f){return _mm_and_si128(_mm_castps_si128(f),_mm_set1_epi32(magnitude));}
inline U vmax(U x,U y){return _mm_max_epu32(x,y);}
inline bool malformed(U x) {
    return _mm_movemask_ps(_mm_castsi128_ps(_mm_cmpgt_epi32(x,_mm_set1_epi32(maxfinite))))!=0;
}
inline D sqd(F f,double q) {
    auto x=_mm256_sub_pd(_mm256_cvtps_pd(f),_mm256_set1_pd(q));
    return _mm256_mul_pd(x,x);
}
inline D plus(D x,D y){return _mm256_add_pd(x,y);}
inline u32 keep(D x,double b){return _mm256_movemask_pd(_mm256_cmp_pd(x,_mm256_set1_pd(b),_CMP_LE_OQ));}
#endif
} // namespace wide
template<bool Track,u32 Ahead>
inline Hit simd(View p,Point q,Stats* s) {
    const u32 n=input(p,q);
    if(!filtered_environment()) return exact_scan<Track>(p,q,n,s);
    Best<Track> best(p,q,s);
    if constexpr(Track) s->estimates+=n;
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
        auto peak=wide::vmax(wide::absbits(x),wide::vmax(wide::absbits(y),wide::absbits(z)));
        if(wide::malformed(peak)) invalid();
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
        validate(p[i]);
        best.offer(i,estimate(p[i],best.center));
    }
    return best.result();
}

// A tighter cube than the candidate on intervals crossing zero:
// compare native floats directly against outward-rounded endpoints.
struct Tight {
    float lo,hi;
    static float outward(double x,bool up) {
        auto b=floor_bits(std::abs(x));
        const bool neg=std::signbit(x);
        if((neg!=up) && b<maxfinite) ++b;
        return std::bit_cast<float>(b | (neg?0x80000000u:0));
    }
    Tight(double q,double r):lo(outward(q-r,false)),hi(outward(q+r,true)) {}
    u32 test(V x) const {
#if defined(__AVX512F__)
        auto a=_mm512_castsi512_ps(x);
        return _mm512_cmp_ps_mask(a,_mm512_set1_ps(lo),_CMP_GE_OQ) &
               _mm512_cmp_ps_mask(a,_mm512_set1_ps(hi),_CMP_LE_OQ);
#else
        auto a=_mm256_castsi256_ps(x);
        return _mm256_movemask_ps(_mm256_and_ps(_mm256_cmp_ps(a,_mm256_set1_ps(lo),_CMP_GE_OQ),
                                                _mm256_cmp_ps(a,_mm256_set1_ps(hi),_CMP_LE_OQ)));
#endif
    }
};
template<bool Track,u32 Ahead>
inline Hit cube(View p,Point q,Stats* s) {
    const u32 n=input(p,q);
    if(!filtered_environment()) return exact_scan<Track>(p,q,n,s);
    Best<Track> best(p,q,s);
    u32 i=0;
    for(;i<std::min(n,32u);++i) {validate(p[i]);best.visit(i);}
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
        if(above(maximum(magnitudes(x),maximum(magnitudes(y),magnitudes(z))),maxfinite)) invalid();
        auto mask=box[0].test(x)&box[1].test(y)&box[2].test(z);
        const auto before=best.answer.id;
        while(mask) {
            best.visit(i+u32(std::countr_zero(mask)));
            mask&=mask-1;
        }
        if(best.answer.id!=before) box=ranges();
    }
    for(;i<n;++i) {validate(p[i]);best.visit(i);}
    return best.result();
}
#endif
} // namespace xnn::binary32::controls
