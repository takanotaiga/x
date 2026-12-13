#pragma once
// QMask: a bounded inverse index of the current *query* cubes.
// No site order/scale assumption, no prepared index, no hidden site pass.
#include "one_shot.hpp"

namespace xnn::micro {
template<std::size_t Q> using Queries = std::array<Point,Q>;
template<std::size_t Q> using Answers = std::array<Hit,Q>;
using Sites = std::span<const Point>;
struct Work {
    u64 sites = 0;       // sites admitted, counted once per checked call
    u64 exact = 0;       // complete pair distances, including initial seeds
    u64 lookups = 0;     // scalar or SIMD logical table entries (not bytes)
    u64 builds = 0;      // complete three-axis maps
    u64 box_inputs = 0;  // site/query inputs to competing cube/stripe filters
};
namespace impl {
template<std::size_t Q>
inline void check(Sites p,const Queries<Q>& q) {
    static_assert(Q>0 && Q<=16);
    if(p.size()>(1u<<29)) throw std::length_error("at most 2^29 sites");
    for(Point a:q) validate(a);
}
template<bool Count,std::size_t Q>
inline void dense(Sites p,const Queries<Q>& q,Answers<Q>& hits,
                  u32 begin,u32 end,Work* w) {
    for(u32 i=begin;i<end;++i) {
        validate(p[i]);
        for(u32 j=0;j<Q;++j) hits[j].offer(squared(p[i],q[j]),i);
    }
    if constexpr(Count) w->exact+=u64(end-begin)*Q;
}
template<bool Count,std::size_t Q>
inline void refine(Point s,u32 i,u32 mask,const Queries<Q>& q,Answers<Q>& hits,Work* w) {
    while(mask) {
        const auto j=std::countr_zero(mask);
        hits[j].offer(squared(s,q[j]),i);
        if constexpr(Count) ++w->exact;
        mask&=mask-1;
    }
}

constexpr i32 bins=1024;
struct Axis {
    i32 origin;
    u32 shift;
    // The two fringe bins are sentinels. Legal signed-30-bit differences
    // fit i32. Right shift of a negative signed integer rounds down in C++20.
    i32 bin(i32 v) const {
        return std::clamp(1+((v-origin)>>shift),0,bins-1);
    }
};
struct Map {
    alignas(64) i32 words[3*bins];
    Axis axes[3];
    template<std::size_t Q>
    void build(const Queries<Q>& q,const Answers<Q>& hits) {
        static_assert(Q>0 && Q<=16);
        i64 radius[Q];
        for(u32 j=0;j<Q;++j) radius[j]=stream::impl::floor_radius(hits[j].d2);
        for(int d=0;d<3;++d) {
            i32 lo[Q],hi[Q];
            i32 left=upper,right=lower;
            for(u32 j=0;j<Q;++j) {
                const i64 x=q[j].axis(d);
                lo[j]=i32(std::max<i64>(lower,x-radius[j]));
                hi[j]=i32(std::min<i64>(upper,x+radius[j]));
                left=std::min(left,lo[j]);
                right=std::max(right,hi[j]);
            }
            auto& a=axes[d];
            a={left,u32(std::bit_width(u32((right-left)/(bins-2))))};
            auto* tab=words+d*bins;
            std::fill_n(tab,bins,0);
            for(u32 j=0;j<Q;++j) {
                const i32 bit=1<<j;
                tab[a.bin(lo[j])]^=bit;
                tab[a.bin(hi[j])+1]^=bit; // interval ends no later than B-2
            }
            i32 active=0;
            for(int k=0;k<bins;++k) { active^=tab[k]; tab[k]=active; }
        }
    }
    u32 lookup(Point s) const {
        return u32(words[axes[0].bin(s.x)] &
                   words[bins+axes[1].bin(s.y)] &
                   words[2*bins+axes[2].bin(s.z)]);
    }
#if defined(__AVX512F__)
    // Each packet has exactly 16 interleaved sites. Gather indices are
    // clipped, and each selected candidate is refined using its real ID.
    template<int D>
    __m512i gather(const stream::impl::Raw& r) const {
        const auto index=_mm512_setr_epi32(D,3+D,6+D,9+D,12+D,15+D,18+D,21+D,
                                24+D,27+D,30+D,33+D,36+D,39+D,42+D,45+D);
        const auto ab=_mm512_permutex2var_epi32(r.a,index,r.b);
        const auto v=_mm512_mask_permutexvar_epi32(ab,D==2?0xfc00:0xf800,index,r.c);
        const auto a=axes[D];
        auto i=_mm512_sub_epi32(v,_mm512_set1_epi32(a.origin));
        i=_mm512_maskz_sra_epi32(0xffff,i,_mm_cvtsi32_si128(int(a.shift)));
        i=_mm512_add_epi32(i,_mm512_set1_epi32(1));
        i=_mm512_maskz_max_epi32(0xffff,i,_mm512_setzero_si512());
        i=_mm512_maskz_min_epi32(0xffff,i,_mm512_set1_epi32(bins-1));
        return _mm512_mask_i32gather_epi32(_mm512_setzero_si512(),0xffff,i,words+D*bins,4);
    }
    __m512i lookup16(const stream::impl::Raw& r) const {
        return _mm512_ternarylogic_epi32(gather<0>(r),gather<1>(r),gather<2>(r),0x80);
    }
#endif
};
static_assert(sizeof(Map)<=3*bins*sizeof(i32)+64);

template<bool Vector,bool Count,std::size_t Q>
inline Answers<Q> solve(Sites p,const Queries<Q>& q,Work* w) {
    check(p,q);
    const u32 n=u32(p.size());
    if constexpr(Count) w->sites+=n;
    Answers<Q> hits{};
    u32 i=std::min(n,512u);
    dense<Count>(p,q,hits,0,i,w);
    Map map;
    for(u32 stop:{8192u,65536u,n}) {
        const u32 end=std::min(stop,n);
        if(i==end) break;
        map.build(q,hits);
        if constexpr(Count) { ++w->builds; w->lookups+=3ull*(end-i); }
#if defined(__AVX512F__)
        if constexpr(Vector) {
            for(;i+16<=end;i+=16) {
                const stream::impl::Raw r(p.data()+i);
                stream::impl::Validator v;
                v.push(r);
                v.check();
                const auto m=map.lookup16(r);
                auto live=u32(_mm512_test_epi32_mask(m,m));
                if(!live) continue;
                u32 flags[16];
                _mm512_storeu_si512(flags,m);
                do {
                    const auto k=std::countr_zero(live);
                    refine<Count>(p[i+k],i+k,flags[k],q,hits,w);
                    live&=live-1;
                } while(live);
            }
        }
#endif
        for(;i<end;++i) {
            validate(p[i]);
            refine<Count>(p[i],i,map.lookup(p[i]),q,hits,w);
        }
    }
    return hits;
}
} // namespace impl

// All queries are known at entry. Returned IDs refer to the unmodified input.
// Counts, when requested, accumulate in *work; the normal path has no counters.
template<bool Vector=true,std::size_t Q>
inline Answers<Q> qmask(Sites p,const Queries<Q>& q,Work* work=nullptr) {
    return work ? impl::solve<Vector,true>(p,q,work) : impl::solve<Vector,false>(p,q,nullptr);
}
} // namespace xnn::micro
