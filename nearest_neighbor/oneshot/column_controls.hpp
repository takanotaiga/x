#pragma once
#include "columns.hpp"
namespace xnn::columns::controls {
// Full SIMD reference computes all three 32x32->64 products and keeps
// both carries of the 66-bit sum. Always read all three native columns.
template<u32 Ahead>
inline Result full(View v,Point q) {
    const auto n=v.count();
    Result best;
    u32 i=0;
#if defined(__AVX512F__)
    auto delta=[](const i32* p,i32 a) {
        auto x=_mm512_loadu_si512(p),y=_mm512_set1_epi32(a);
        auto u=_mm512_mask_max_epi32(x,0xffff,x,y);
        auto w=_mm512_mask_min_epi32(x,0xffff,x,y);
        return _mm512_sub_epi32(u,w);
    };
    auto odd=[](__m512i a) {return _mm512_maskz_srli_epi64(0xff,a,32);};
    auto eval=[&](__m512i x,__m512i y,__m512i z,u32 start) {
        auto sq=[](__m512i a) { return _mm512_maskz_mul_epu32(0xff,a,a); };
        auto a=sq(x),ab=_mm512_add_epi64(a,sq(y)),abc=_mm512_add_epi64(ab,sq(z));
        unsigned carry1=_mm512_cmplt_epu64_mask(ab,a),carry2=_mm512_cmplt_epu64_mask(abc,ab);
        unsigned mask=255u;
        if(!best.high) {
            auto limit=_mm512_set1_epi64(std::bit_cast<i64>(best.low));
            mask=_mm512_cmple_epu64_mask(abc,limit)&~(carry1|carry2);
        }
        if(!mask) return;
        auto low=std::bit_cast<std::array<u64,8>>(abc);
        do {
            auto lane=std::countr_zero(mask);
            u32 high=((carry1>>lane)&1u)+((carry2>>lane)&1u);
            best.consider(high,low[lane],start+2*lane);
            mask&=mask-1;
        } while(mask);
    };
    for(;i+16<=n;i+=16) {
        if constexpr(Ahead) if(i+Ahead<n) {
            prefetch(v.x.data()+i+Ahead);
            prefetch(v.y.data()+i+Ahead);
            prefetch(v.z.data()+i+Ahead);
        }
        auto x=delta(v.x.data()+i,q.x),y=delta(v.y.data()+i,q.y),z=delta(v.z.data()+i,q.z);
        eval(x,y,z,i);
        eval(odd(x),odd(y),odd(z),i+1);
    }
#elif defined(__AVX2__)
    auto delta=[](const i32* p,i32 a) {
        auto x=_mm256_loadu_si256(reinterpret_cast<const __m256i*>(p)),y=_mm256_set1_epi32(a);
        return _mm256_sub_epi32(_mm256_max_epi32(x,y),_mm256_min_epi32(x,y));
    };
    auto odd=[](__m256i a) {return _mm256_srli_epi64(a,32);};
    auto eval=[&](__m256i x,__m256i y,__m256i z,u32 start) {
        auto sq=[](__m256i a) { return _mm256_mul_epu32(a,a); };
        auto a=sq(x),ab=_mm256_add_epi64(a,sq(y)),abc=_mm256_add_epi64(ab,sq(z));
        auto lt=[](__m256i a,__m256i b) {
            auto bias=_mm256_set1_epi64x(INT64_MIN);
            auto less=_mm256_cmpgt_epi64(_mm256_xor_si256(b,bias),_mm256_xor_si256(a,bias));
            return unsigned(_mm256_movemask_pd(_mm256_castsi256_pd(less)));
        };
        unsigned carry1=lt(ab,a),carry2=lt(abc,ab),mask=15;
        if(!best.high) {
            auto limit=_mm256_set1_epi64x(std::bit_cast<i64>(best.low));
            mask&=~(lt(limit,abc)|carry1|carry2);
        }
        if(!mask) return;
        auto low=std::bit_cast<std::array<u64,4>>(abc);
        do {
            auto lane=std::countr_zero(mask);
            u32 high=((carry1>>lane)&1u)+((carry2>>lane)&1u);
            best.consider(high,low[lane],start+2*lane);
            mask&=mask-1;
        } while(mask);
    };
    for(;i+8<=n;i+=8) {
        if constexpr(Ahead) if(i+Ahead<n && !(i%16)) {
            prefetch(v.x.data()+i+Ahead);
            prefetch(v.y.data()+i+Ahead);
            prefetch(v.z.data()+i+Ahead);
        }
        auto x=delta(v.x.data()+i,q.x),y=delta(v.y.data()+i,q.y),z=delta(v.z.data()+i,q.z);
        eval(x,y,z,i);
        eval(odd(x),odd(y),odd(z),i+1);
    }
#endif
    for(;i<n;++i) best.offer(v.at(i),q,i);
    return best;
}
// No sparse staging: intersect three masks per SIMD block, computing
// a complete distance only for survivors. Full column bandwidth.
template<u32 Ahead>
inline Result cube(View v,Point q) {
    const auto n=v.count();
    Result h;
    const u32 seed=std::min(n,64u);
    u32 i=0;
    for(;i<seed;++i) h.offer(v.at(i),q,i);
    using impl::Screen;
    using impl::Range;
    auto r=impl::radius(h);
    Screen a(Range(q.x,r)),b(Range(q.y,r)),c(Range(q.z,r));
    for(;i+impl::W<=n;i+=impl::W) {
        if constexpr(Ahead) if(i+Ahead<n) {
            prefetch(v.x.data()+i+Ahead);
            prefetch(v.y.data()+i+Ahead);
            prefetch(v.z.data()+i+Ahead);
        }
        auto mask=a.mask(v.x.data()+i)&b.mask(v.y.data()+i)&c.mask(v.z.data()+i);
        if(!mask) continue;
        const auto old=h;
        do {
            auto j=i+std::countr_zero(mask);
            h.offer(v.at(j),q,j);
            mask&=mask-1;
        } while(mask);
        if(h!=old) {
            r=impl::radius(h);
            a=Screen(Range(q.x,r)); b=Screen(Range(q.y,r)); c=Screen(Range(q.z,r));
        }
    }
    for(;i<n;++i) h.offer(v.at(i),q,i);
    return h;
}
inline Result partial(View v,Point q) {
    const auto n=v.count();
    Result h;
    for(u32 i=0;i<n;++i) {
        auto d=[](i32 a,i32 b){u64 u=u64(i64(a)-b);return u*u;};
        u64 a=d(v.x[i],q.x);
        if(!h.high && a>h.low) continue;
        u64 ab=a+d(v.y[i],q.y);
        if(!h.high && (ab<a || ab>h.low)) continue;
        u64 sum=ab+d(v.z[i],q.z);
        h.consider(u32(ab<a)+u32(sum<ab),sum,i);
    }
    return h;
}
} // namespace xnn::columns::controls
