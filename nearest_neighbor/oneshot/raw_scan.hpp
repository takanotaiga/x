#pragma once
// Direct, exact all-distance SIMD scan. Reads 12-byte AoS Point records
// in place; no gather buffers, copies of the index or precomputation.
#include "exact_nn.hpp"
#include <cstddef>

namespace xnn::raw {
static_assert(sizeof(Point)==12);
inline void check(const std::vector<Point>& pts,Point q) {
    validate(q);
    if(pts.size()>(1u<<29)) throw std::length_error("at most 2^29 sites");
}
inline void invalid() { throw std::out_of_range("expected signed 30-bit coordinates"); }
#if defined(__AVX512F__)
using V=__m512i;
constexpr u32 width=16;
inline V read(const void* p) { return _mm512_loadu_si512(p); }
inline V set(i32 x) {return _mm512_set1_epi32(x);}
inline V sub(V a,V b) {return _mm512_sub_epi32(a,b);}
inline V bit_or(V a,V b) {return _mm512_or_si512(a,b);}
inline bool bad(V bits) {
    return _mm512_test_epi32_mask(bits,set(-(1<<30)))!=0;
}
#elif defined(__AVX2__)
using V=__m256i;
constexpr u32 width=8;
inline V read(const void* p) { return _mm256_loadu_si256(static_cast<const V*>(p)); }
inline V set(i32 x) {return _mm256_set1_epi32(x);}
inline V sub(V a,V b) {return _mm256_sub_epi32(a,b);}
inline V bit_or(V a,V b) {return _mm256_or_si256(a,b);}
inline bool bad(V bits) {
    return !_mm256_testz_si256(bits,set(-(1<<30)));
}
#endif

#if defined(__AVX512F__) || defined(__AVX2__)
struct Validator {
    V a=set(0),b=set(0),c=set(0);
    void accumulate(V x,V y,V z) {
        a=bit_or(a,sub(x,set(lower)));
        b=bit_or(b,sub(y,set(lower)));
        c=bit_or(c,sub(z,set(lower)));
    }
    void finish() const { if(bad(bit_or(a,bit_or(b,c)))) invalid(); }
};
#endif
#ifdef XNN_STREAM8
template<bool Ahead,u32 Distance=256,u32 Streams=1,u32 Bundle=1>
#else
template<bool Ahead,u32 Distance=256>
#endif
inline Hit scan(const std::vector<Point>& pts,Point q) {
    check(pts,q);
    Hit h;
    const auto n=u32(pts.size());
    u32 i=0;
#if defined(__AVX512F__)
    // Subtract in the original interleaved order. Lanes 0,2,...,14 of
    // each permutation feed signed 32x32->64 products. Each of the two
    // groups of eight points needs only two source vectors.
    Validator validator;
    alignas(64) i32 shifts[3*width], order[6][width];
    for (u32 j=0;j<3*width;++j) shifts[j]=q.axis(j%3);
    for (u32 d=0;d<6;++d) for (u32 j=0;j<width;++j)
        order[d][j]=i32(3*(j/2)+d%3+8*(d/3));
    const auto a0=read(shifts),a1=read(shifts+width),a2=read(shifts+2*width);
    const auto ox=read(order[0]),oy=read(order[1]),oz=read(order[2]);
    const auto ox1=read(order[3]),oy1=read(order[4]),oz1=read(order[5]);
    auto norm=[](V x,V y,V z) {
        auto sq=[](V v) {return _mm512_maskz_mul_epi32(0xff,v,v);};
        return _mm512_add_epi64(_mm512_add_epi64(sq(x),sq(y)),sq(z));
    };
#ifdef XNN_STREAM8
    static_assert(Streams>=1 && Streams<=16 && Bundle>=1 && Bundle<=8);
    constexpr u32 unit=width*Bundle;
    const u32 len=(n/(unit*Streams))*unit;
    i=len*Streams;
    for(u32 rel=0;rel<len;rel+=unit)
    for(u32 part=0;part<Streams;++part)
    for(u32 j=0;j<Bundle;++j) {
        const u32 i=rel+part*len+j*width;
#else
    constexpr u32 Streams=1;
    for(;i+width<=n;i+=width) {
#endif
        if constexpr(Ahead) {
            if(i+Distance+width<=n) {
                const auto* next=reinterpret_cast<const std::byte*>(pts.data()+i+Distance);
                for(u32 k=0;k<width*sizeof(Point);k+=64) prefetch(next+k);
            }
        }
        const auto* data=reinterpret_cast<const unsigned char*>(pts.data()+i);
        auto a=read(data),b=read(data+sizeof(V)),c=read(data+2*sizeof(V));
        validator.accumulate(a,b,c);
        a=sub(a,a0);b=sub(b,a1);c=sub(c,a2);
        const auto d0=norm(_mm512_permutex2var_epi32(a,ox,b),
                           _mm512_permutex2var_epi32(a,oy,b),
                           _mm512_permutex2var_epi32(a,oz,b));
        const auto d1=norm(_mm512_permutex2var_epi32(b,ox1,c),
                           _mm512_permutex2var_epi32(b,oy1,c),
                           _mm512_permutex2var_epi32(b,oz1,c));
        // Sequential order only needs strict improvements. Interleaved
        // streams can improve on ties too, so preserve the ID rule.
        const auto dm=_mm512_mask_min_epi64(d0,0xff,d0,d1);
        const auto limit=_mm512_set1_epi64(h.d2);
        if (Streams==1?_mm512_cmplt_epi64_mask(dm,limit):_mm512_cmple_epi64_mask(dm,limit)) {
            const auto best=_mm512_reduce_min_epi64(dm);
            const auto target=_mm512_set1_epi64(best);
            const unsigned lo=_mm512_cmpeq_epi64_mask(d0,target);
            const unsigned hi=_mm512_cmpeq_epi64_mask(d1,target);
            const auto id=i+std::countr_zero(lo|(hi<<8));
            if constexpr(Streams==1) { h.id=id; h.d2=best; }
            else h.offer(best,id);
        }
    }
    validator.finish();
#elif defined(__AVX2__)
    Validator validator;
    constexpr u32 lanes=width/2;
    alignas(64) i32 idx[3][width];
    for(int d=0;d<3;++d)
        for(u32 j=0;j<width;++j) idx[d][j]=3*j+d;
    const V ix=read(idx[0]),iy=read(idx[1]),iz=read(idx[2]);
    const V qx=set(q.x),qy=set(q.y),qz=set(q.z);
    auto fill=[](i64 t) { return _mm256_set1_epi64x(t); };
    auto sum=[](V x,V y) { return _mm256_add_epi64(x,y); };
    auto sq=[](V x) { return _mm256_mul_epi32(x,x); };
    auto high=[](V x) { return _mm256_srli_epi64(x,32); };
    auto merge=[](V a,V b,V c,V order) {
        const auto x=_mm256_permutevar8x32_epi32(a,order);
        const auto y=_mm256_permutevar8x32_epi32(b,order);
        const auto z=_mm256_permutevar8x32_epi32(c,order);
        auto v=_mm256_blendv_epi8(x,y,_mm256_cmpgt_epi32(order,set(width-1)));
        return _mm256_blendv_epi8(v,z,_mm256_cmpgt_epi32(order,set(2*width-1)));
    };
    auto replace=[](V& best,V& ids,V dist,V pos) {
        const auto lt=_mm256_cmpgt_epi64(best,dist);
        ids=_mm256_blendv_epi8(ids,pos,lt);
        best=_mm256_blendv_epi8(best,dist,lt);
    };
    auto norm=[&](V x,V y,V z) { return sum(sum(sq(x),sq(y)),sq(z)); };
    alignas(64) i64 even[lanes],odd[lanes];
    for(u32 j=0;j<lanes;++j) { even[j]=2*j; odd[j]=2*j+1; }
    auto pe=read(even),po=read(odd),be=fill(h.d2),bo=be,ie=fill(none),io=ie;
    for(;i+width<=n;i+=width) {
        if constexpr(Ahead) {
            if(i+Distance+width<=n) {
                const auto* next=reinterpret_cast<const std::byte*>(pts.data()+i+Distance);
                for(u32 k=0;k<width*sizeof(Point);k+=64) prefetch(next+k);
            }
        }
        const auto* data=reinterpret_cast<const unsigned char*>(pts.data()+i);
        auto a=read(data),b=read(data+sizeof(V)),c=read(data+2*sizeof(V));
        validator.accumulate(a,b,c);
        auto dx=sub(merge(a,b,c,ix),qx),dy=sub(merge(a,b,c,iy),qy),dz=sub(merge(a,b,c,iz),qz);
        replace(be,ie,norm(dx,dy,dz),pe);
        replace(bo,io,norm(high(dx),high(dy),high(dz)),po);
        pe=sum(pe,fill(width));po=sum(po,fill(width));
    }
    validator.finish();
    auto reduce=[&](V d,V id) {
        auto ds=std::bit_cast<std::array<i64,lanes>>(d);
        auto ids=std::bit_cast<std::array<i64,lanes>>(id);
        for(u32 j=0;j<lanes;++j) h.offer(ds[j],u32(ids[j]));
    };
    reduce(be,ie); reduce(bo,io);
#endif
    for(;i<n;++i) { validate(pts[i]); h.offer(squared(q,pts[i]),i); }
    return h;
}
inline Hit full(const std::vector<Point>& pts,Point q) {return scan<false>(pts,q);}
} // namespace xnn::raw
