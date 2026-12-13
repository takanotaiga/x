#pragma once
#include "one_shot.hpp"
#if !defined(__AVX512BW__) || !defined(__BMI2__) || !defined(XNN_STREAM8)
#error "this optional experiment needs AVX-512BW, BMI2 and XNN_STREAM8"
#endif

namespace xnn::stream::diagnostic {
using namespace impl;
struct PairRange {
    V shift,limit;
    PairRange(V center,V r) {
        // Each low half accepts legal signed-30 input. Each high half
        // accepts only the OUTSIDE of the projected interval. Unsigned
        // modular subtraction makes both tests a single <= comparison.
        const auto mask=fill(-65536);
        const auto high=_mm512_and_si512(add(center,r),mask);
        const auto low=_mm512_and_si512(sub(center,r),mask);
        shift=sub(fill(-65536+8192),high);
        limit=sub(fill(std::bit_cast<i32>(0xfffe3fffu)),sub(high,low));
    }
    __mmask32 update(__mmask32 old,V x) const {
        constexpr i32 a=0x03020302,b=0x07060706,c=0x0b0a0b0a,d=0x0f0e0f0e;
        const auto pattern=_mm512_setr_epi32(a,b,c,d,a,b,c,d,a,b,c,d,a,b,c,d);
        const auto upper=_mm512_shuffle_epi8(x,pattern);
        return _mm512_mask_cmple_epu16_mask(old,_mm512_add_epi16(upper,shift),limit);
    }
};
struct Dual {
    PairRange a,b,c;
    Dual(Point q,u32 r):
        a(pattern(q.x,q.y,q.z),fill(i32(r))),
        b(pattern(q.y,q.z,q.x),fill(i32(r))),
        c(pattern(q.z,q.x,q.y),fill(i32(r))) {}
};
inline u64 unpack(u32 a,u32 b,u32 c) {
    // Complemented alternating bits: any invalid lane, any in-range
    // coordinate. Matching the latter across XYZ is a conservative test.
    if((a|b|c)&0x55555555u) throw std::out_of_range("expected signed 30-bit coordinates");
    auto pack=[](u32 bits){return u64(_pext_u32(bits,0xaaaaaaaau));};
    const u64 m=pack(a)|(pack(b)<<16)|(pack(c)<<32);
    return m&(m>>1)&(m>>2)&0x249249249249ull;
}

// When Search=false this is a traffic proxy, NOT a nearest-neighbor
// implementation. It validates every raw site and returns the sentinel.
template<bool Search,bool Track=false,u32 Streams=8,u32 Ahead=128>
inline Hit pass(std::span<const Point> p,Point q,Stats* s=nullptr) {
    static_assert(W==16 && (Streams==8 || Streams==1));
    input(p,q);
    const auto n=u32(p.size()),seed=std::min(n,32u);
    Hit best;
    for(u32 j=0;j<seed;++j) {
        if constexpr(Search) offer(best,p[j],q,j);
        else validate(p[j]);
    }
    if constexpr(Track) {s->read+=n;s->exact+=seed;}
    if(seed==n) return best;
    constexpr u32 span=4*W;
    const u32 len=((n-seed)/(span*Streams))*span;
    Validator validator;
    Dual gate(q,Search?floor_radius(best.d2):0);
    for(u32 rel=0;rel<len;rel+=span)
    for(u32 part=0;part<Streams;++part) {
        const auto i=seed+rel+part*len;
        if(i+Ahead+span<=n) {
            const auto* next=reinterpret_cast<const std::byte*>(p.data()+i+Ahead);
            for(u32 k=0;k<sizeof(Point)*span;k+=64) prefetch(next+k);
        }
        __mmask32 a=~0u,b=~0u,c=~0u;
        for(u32 j=0;j<4;++j) {
            const Raw block(p.data()+i+j*W);
            if constexpr(Search) {
                a=gate.a.update(a,block.a);
                b=gate.b.update(b,block.b);
                c=gate.c.update(c,block.c);
            } else validator.push(block);
        }
        if constexpr(Search) {
            auto mask=unpack(~a,~b,~c);
            if(!mask) continue;
            const auto old=best.d2;
            do {
                const auto k=i+u32(std::countr_zero(mask))/3;
                for(u32 j=0;j<4;++j) {
                    auto index=k+j*W;
                    offer(best,p[index],q,index);
                }
                if constexpr(Track) s->exact+=4;
                mask&=mask-1;
            } while(mask);
            if(best.d2<old) {
                gate=Dual(q,floor_radius(best.d2));
                if constexpr(Track) ++s->updates;
            }
        }
    }
    // Same exact 32-bit window as stream8 for its small residual tail.
    u32 i=seed+Streams*len;
    Envelope env(q,Search?floor_radius(best.d2):0);
    for(;i+W<=n;i+=W) {
        const Raw block(p.data()+i);
        validator.push(block);
        if constexpr(Search) {
            auto mask=env.survivors(block);
            if(!mask) continue;
            const auto old=best.d2;
            do {
                const auto j=i+u32(std::countr_zero(mask))/3;
                offer(best,p[j],q,j);
                if constexpr(Track) ++s->exact;
                mask&=mask-1;
            } while(mask);
            if(best.d2<old) {
                env=Envelope(q,floor_radius(best.d2));
                if constexpr(Track) ++s->updates;
            }
        }
    }
    validator.check();
    if constexpr(Track) s->exact+=n-i;
    for(;i<n;++i) {
        if constexpr(Search) offer(best,p[i],q,i);
        else validate(p[i]);
    }
    return best;
}
} // namespace xnn::stream::diagnostic
