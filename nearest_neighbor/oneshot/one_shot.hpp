#pragma once
#include "exact_nn.hpp"
#include <cstddef>
#include <cstring>
#include <span>

// Query-dependent exact scans over raw, unpadded XYZ triples.
namespace xnn::stream {
static_assert(sizeof(Point)==12 && offsetof(Point,y)==4 && offsetof(Point,z)==8);
struct Stats {
    u64 read=0;          // input triples inspected including validation
    u64 exact=0;         // full squared Euclidean distances
    u64 updates=0;       // envelope changes after the prefix
};
namespace impl {
inline void input(std::span<const Point> p, Point q) {
    validate(q);
    if (p.size()>(1u<<29)) throw std::length_error("at most 2^29 points");
}
inline u32 floor_radius(i64 d2) {
    // A double sqrt is just a hint. Correct against the integer distance
    // before using it as an exclusion bound; never round a candidate away.
    i64 r=static_cast<i64>(std::sqrt(double(d2)));
    while(square(r)>d2) --r;
    while(square(r+1)<=d2) ++r;
    return u32(std::min(r,(i64(1)<<30)-1));
}
inline void offer(Hit& h,Point p,Point q,u32 i) {
    validate(p);
    h.offer(squared(p,q),i);
}
#if defined(__AVX512F__) || defined(__AVX2__)
#if defined(__AVX512F__)
using V=__m512i;
constexpr u32 W=16;
inline V fill(i32 x) {return _mm512_set1_epi32(x);}
inline V sub(V x,V y) {return _mm512_sub_epi32(x,y);}
inline V add(V x,V y) {return _mm512_add_epi32(x,y);}
inline V unite(V x,V y) {return _mm512_or_si512(x,y);}
inline V pattern(i32 x,i32 y,i32 z) {
    return _mm512_setr_epi32(x,y,z,x,y,z,x,y,z,x,y,z,x,y,z,x);
}
#else
using V=__m256i;
constexpr u32 W=8;
inline V fill(i32 x) {return _mm256_set1_epi32(x);}
inline V sub(V x,V y) {return _mm256_sub_epi32(x,y);}
inline V add(V x,V y) {return _mm256_add_epi32(x,y);}
inline V unite(V x,V y) {return _mm256_or_si256(x,y);}
inline V pattern(i32 x,i32 y,i32 z) {
    return _mm256_setr_epi32(x,y,z,x,y,z,x,y);
}
#endif
struct Raw {
    V a,b,c;
    explicit Raw(const Point* p) {
        // memcpy admits arbitrary alignment without casting Point* to a
        // strided int array. Each load is contained within W whole records.
        const auto *src=reinterpret_cast<const std::byte*>(p);
        std::memcpy(&a,src,sizeof(V));
        std::memcpy(&b,src+sizeof(V),sizeof(V));
        std::memcpy(&c,src+2*sizeof(V),sizeof(V));
    }
};
struct Validator {
    V a=fill(0),b=fill(0),c=fill(0);
    void push(const Raw& x) {
        auto bias=fill(1<<29);
        a=unite(a,add(x.a,bias));
        b=unite(b,add(x.b,bias));
        c=unite(c,add(x.c,bias));
    }
    void check() const {
        V value=unite(a,unite(b,c));
        V high=fill(-(1<<30));
#if defined(__AVX512F__)
        if(_mm512_test_epi32_mask(value,high))
#else
        if(!_mm256_testz_si256(value,high))
#endif
            throw std::out_of_range("expected signed 30-bit coordinates");
    }
};
struct Envelope {
    V a,b,c,r;
    explicit Envelope(Point q,u32 radius) {
#if defined(__AVX512F__)
        const auto lo=sub(pattern(q.x,q.y,q.z),fill(i32(radius)));
        a=lo;
        b=sub(pattern(q.y,q.z,q.x),fill(i32(radius)));
        c=sub(pattern(q.z,q.x,q.y),fill(i32(radius)));
        r=fill(i32(2*radius));
#else
        a=pattern(q.x,q.y,q.z);
        b=pattern(q.z,q.x,q.y);
        c=pattern(q.y,q.z,q.x);
        r=fill(i32(radius));
#endif
    }
    u64 qualify(V x,V ref) const {
#if defined(__AVX512F__)
        return _mm512_cmple_epu32_mask(sub(x,ref),r);
#else
        V outside=_mm256_cmpgt_epi32(_mm256_abs_epi32(sub(x,ref)),r);
        return 255u^u32(_mm256_movemask_ps(_mm256_castsi256_ps(outside)));
#endif
    }
    u64 survivors(const Raw& x) const {
        const u64 m=qualify(x.a,a)|(qualify(x.b,b)<<W)|(qualify(x.c,c)<<(2*W));
        // The three masks concatenate to one bit per coordinate. A record
        // survives only if its x, y, z bits are set, even across loads.
        return m&(m>>1)&(m>>2)&0x249249249249ull;
    }
};
#ifdef XNN_STREAM8
template<bool Track,u32 Group=4,u32 Ahead=256,bool MinFold=false,u32 Streams=1>
#else
template<bool Track,u32 Group=4,u32 Ahead=256,bool MinFold=false>
#endif
inline Hit window(std::span<const Point> p,Point q,Stats* s) {
    input(p,q);
    Hit best;
    const u32 n=u32(p.size());
    u32 i=0;
    if constexpr(Track) s->read+=n;
    const u32 seed=std::min(n,32u);
    for(;i<seed;++i) offer(best,p[i],q,i);
    if constexpr(Track) s->exact+=seed;
    if(i==n) return best;
    Envelope env(q,floor_radius(best.d2));
    Validator validator;
    // One group (four blocks by default) shares a survivor mask. For each XYZ
    // lane we keep the union of in-envelope coordinates across blocks.
    // Cross-block combinations can produce false positives; never discard
    // any member of a surviving stripe. The exact min-ID comparison below
    // is essential because the stripe iteration can reorder equal sites.
    {
        static_assert(Group>=1 && Group<=16 && Ahead<65536);
        constexpr u32 span=Group*W;
#ifdef XNN_STREAM8
        static_assert(Streams>=1 && Streams<=16);
        // Optional round-robin stripes across disjoint contiguous runs.
        const u32 len=((n-i)/(span*Streams))*span;
        const u32 base=i;
        i+=len*Streams;
        for(u32 rel=0;rel<len;rel+=span)
        for(u32 part=0;part<Streams;++part) {
            const u32 i=base+rel+part*len;
#else
        for(;i+span<=n;i+=span) {
#endif
            if(Ahead && i+Ahead+span<=n) {
                const auto* next=reinterpret_cast<const std::byte*>(p.data()+i+Ahead);
                for(u32 k=0;k<sizeof(Point)*span;k+=64) prefetch(next+k);
            }
#if defined(__AVX512F__)
            u64 m;
            if constexpr(MinFold) {
                // A coordinate passes if any block's unsigned offset is
                // <= 2R. Integer vector minima avoid a mask dependency
                // chain; comparisons occur only after all blocks arrive.
                V a=fill(-1),b=a,c=a;
                for(u32 j=0;j<Group;++j) {
                    const Raw block(p.data()+i+j*W);
                    validator.push(block);
                    a=_mm512_mask_min_epu32(a,0xffff,a,sub(block.a,env.a));
                    b=_mm512_mask_min_epu32(b,0xffff,b,sub(block.b,env.b));
                    c=_mm512_mask_min_epu32(c,0xffff,c,sub(block.c,env.c));
                }
                auto pass=[&](V x) {return u64(_mm512_cmple_epu32_mask(x,env.r));};
                m=pass(a)|(pass(b)<<W)|(pass(c)<<(2*W));
            } else {
                // Each mask retains lanes outside the window in ALL blocks.
                __mmask16 ma=0xffff,mb=0xffff,mc=0xffff;
                for(u32 j=0;j<Group;++j) {
                    const Raw block(p.data()+i+j*W);
                    validator.push(block);
                    ma=_mm512_mask_cmp_epu32_mask(ma,sub(block.a,env.a),env.r,_MM_CMPINT_GT);
                    mb=_mm512_mask_cmp_epu32_mask(mb,sub(block.b,env.b),env.r,_MM_CMPINT_GT);
                    mc=_mm512_mask_cmp_epu32_mask(mc,sub(block.c,env.c),env.r,_MM_CMPINT_GT);
                }
                m=~(u64(ma)|(u64(mb)<<W)|(u64(mc)<<(2*W)));
            }
#else
            V a=fill(INT32_MAX),b=a,c=a;
            for(u32 j=0;j<Group;++j) {
                const Raw block(p.data()+i+j*W);
                validator.push(block);
                a=_mm256_min_epi32(a,_mm256_abs_epi32(sub(block.a,env.a)));
                b=_mm256_min_epi32(b,_mm256_abs_epi32(sub(block.b,env.b)));
                c=_mm256_min_epi32(c,_mm256_abs_epi32(sub(block.c,env.c)));
            }
            auto bad=[&](V x){return u64(_mm256_movemask_ps(_mm256_castsi256_ps(_mm256_cmpgt_epi32(x,env.r))));};
            const u64 m=~(bad(a)|(bad(b)<<W)|(bad(c)<<(2*W)));
#endif
            u64 mask=m&(m>>1)&(m>>2)&(W==16?0x249249249249ull:0x249249ull);
            if(!mask) continue;
            const auto old=best.d2;
            do {
                const auto k=i+u32(std::countr_zero(mask))/3;
                for(u32 j=0;j<Group;++j) {
                    const u32 index=k+j*W;
                    offer(best,p[index],q,index);
                }
                if constexpr(Track) s->exact+=Group;
                mask&=mask-1;
            } while(mask);
            if(best.d2<old) {
                env=Envelope(q,floor_radius(best.d2));
                if constexpr(Track) ++s->updates;
            }
        }
    }
    for(;i+W<=n;i+=W) {
        const Raw block(p.data()+i);
        validator.push(block);
        auto mask=env.survivors(block);
        if(!mask) continue;
        const i64 old=best.d2;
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
    validator.check();
    if constexpr(Track) s->exact+=n-i;
    for(;i<n;++i) offer(best,p[i],q,i);
    return best;
}
#else
#ifdef XNN_STREAM8
template<bool Track,u32 Group=4,u32 Ahead=256,bool MinFold=false,u32 Streams=1>
#else
template<bool Track,u32 Group=4,u32 Ahead=256,bool MinFold=false>
#endif
inline Hit window(std::span<const Point> p,Point q,Stats* s) {
    input(p,q);
    Hit best;
    if constexpr(Track) s->read+=p.size();
    for(u32 i=0;i<p.size();++i) {
        const auto a=p[i];
        validate(a);
        if(square(i64(a.x)-q.x)>best.d2 || square(i64(a.y)-q.y)>best.d2 ||
           square(i64(a.z)-q.z)>best.d2) continue;
        best.offer(squared(a,q),i);
        if constexpr(Track) ++s->exact;
    }
    return best;
}
#endif
} // namespace impl
inline Hit nearest(std::span<const Point> p,Point q,Stats* s=nullptr) {
    return s ? impl::window<true>(p,q,s) : impl::window<false>(p,q,nullptr);
}
} // namespace xnn::stream
