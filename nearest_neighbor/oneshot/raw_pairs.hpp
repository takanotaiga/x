#pragma once
#include "raw_scan.hpp"
namespace xnn::raw {
#if defined(__AVX2__) && !defined(__AVX512F__)
// Alternative checked full scan. Two overlapping 128-bit reads per pair
// of XYZ sites eliminate general 3-way lane permutations. In each half:
//
//    a = x0 y0 z0 x1      b = z0 x1 y1 z1
//
// Use the even lanes of (x0, z1), (y0, x1) and (z0, y1) as arguments
// for three signed 32x32 -> 64 multiplies; regrouping the axes is exact.
template<bool Ahead>
inline Hit pairs(const std::vector<Point>& pts,Point q) {
    check(pts,q);
    Hit h;
    const u32 n=u32(pts.size());
    const auto qa=_mm256_setr_epi32(q.x,q.y,q.z,q.x,q.x,q.y,q.z,q.x);
    const auto qb=_mm256_setr_epi32(q.z,q.x,q.y,q.z,q.z,q.x,q.y,q.z);
    V bad_a=set(0),bad_b=set(0);
    u32 i=0;
    for(;i+4<=n;i+=4) {
        if constexpr(Ahead) {
            if(i+256<n) prefetch(pts.data()+i+256);
        }
        const auto* src=reinterpret_cast<const unsigned char*>(pts.data()+i);
        auto two=[](const unsigned char* p) {
            auto load=[](const unsigned char* x) {
                return _mm_loadu_si128(reinterpret_cast<const __m128i*>(x));
            };
            return _mm256_inserti128_si256(_mm256_castsi128_si256(load(p)),load(p+24),1);
        };
        V a=two(src),b=two(src+8);
        bad_a=bit_or(bad_a,sub(a,set(lower)));
        bad_b=bit_or(bad_b,sub(b,set(lower)));
        a=sub(a,qa);b=sub(b,qb);
        const auto x=_mm256_blend_epi32(a,_mm256_srli_epi64(b,32),0x44);
        const auto y=_mm256_srli_epi64(a,32);
        const auto d=_mm256_add_epi64(_mm256_mul_epi32(b,b),
            _mm256_add_epi64(_mm256_mul_epi32(x,x),_mm256_mul_epi32(y,y)));
        auto lt=_mm256_cmpgt_epi64(_mm256_set1_epi64x(h.d2),d);
        if(_mm256_movemask_pd(_mm256_castsi256_pd(lt))) {
            auto lanes=std::bit_cast<std::array<i64,4>>(d);
            for(u32 j=0;j<4;++j) h.offer(lanes[j],i+j);
        }
    }
    if(bad(bit_or(bad_a,bad_b))) invalid();
    for(;i<n;++i) {validate(pts[i]); h.offer(squared(q,pts[i]),i);}
    return h;
}
#endif
} // namespace xnn::raw
