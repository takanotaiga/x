#pragma once
// Exact binary32 3D 1-NN from three native columns. No point packing.
// Requires strict, ordinary IEC 60559 arithmetic (not fast-math).
#if defined(__FAST_MATH__) || (defined(__FINITE_MATH_ONLY__) && __FINITE_MATH_ONLY__)
#error "Binary32 exact filtering requires strict FP"
#endif
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cfenv>
#include <cfloat>
#include <cstdint>
#include <limits>
#include <span>
#include <stdexcept>
#if defined(__SSE__) || defined(__AVX2__) || defined(__AVX512F__)
#include <immintrin.h>
#endif

namespace xnn::binary32 {
using u32=std::uint32_t;
using u64=std::uint64_t;
static_assert(sizeof(float)==4 && sizeof(double)==8 &&
              std::numeric_limits<float>::is_iec559 && std::numeric_limits<double>::is_iec559 &&
              std::numeric_limits<float>::digits==24 && std::numeric_limits<double>::digits==53);
static_assert(9*64>=558); // 3 * ((2^129)*2^149)^2 < 2^558
constexpr u32 none=UINT32_MAX;
struct Point {float x,y,z;};
struct View {
    std::span<const float> x,y,z;
    Point operator[](u32 i) const {return {x[i],y[i],z[i]};}
};
struct Distance {
    // Actual squared Euclidean distance = integer represented by word * 2^-298.
    std::array<u64,9> word{}; // least significant word first
    friend bool operator==(const Distance&,const Distance&)=default;
    bool operator<(const Distance& other) const {
        for(int i=8;i>=0;--i)
            if(word[i]!=other.word[i]) return word[i]<other.word[i];
        return false;
    }
};
struct Hit {
    Distance d2{};
    u32 id=none;
    friend bool operator==(const Hit&,const Hit&)=default;
};
struct Stats {
    u64 estimates=0; // complete binary64 distance estimates
    u64 ambiguous=0; // exact comparisons (including true ties)
    u64 dyadics=0;   // exact distances materialized, including final result
};
namespace detail {
constexpr u32 magnitude=0x7fffffffu, maxfinite=0x7f7fffffu;
inline u32 bits(float v) {return std::bit_cast<u32>(v);}
inline bool valid(float v) {return (bits(v)&magnitude)<=maxfinite;}
[[noreturn]] inline void invalid() {
    throw std::domain_error("expected finite binary32 coordinates");
}
inline void validate(Point a) {
    if(!valid(a.x)||!valid(a.y)||!valid(a.z)) invalid();
}
inline u32 input(View p, Point q) {
    if(p.x.size()!=p.y.size() || p.y.size()!=p.z.size())
        throw std::invalid_argument("unequal column sizes");
    if(p.x.size()>(1u<<29)) throw std::length_error("at most 2^29 sites");
    validate(q);
    return u32(p.x.size());
}
struct Atom {
    u32 sign,exp;
    u64 mant;
    explicit Atom(float x) {
        const auto b=bits(x),e=(b&magnitude)>>23;
        sign=b>>31;
        exp=e?e-1:0;
        mant=(b&0x7fffffu)|(e?(1u<<23):0u);
    }
};
// Integer decomposition of binary32, not a rounded float subtraction.
template<bool Minus>
inline void limb(Distance& d,u32 i,u64 v) {
    while(v) {
        const auto old=d.word[i];
        const auto sum=Minus?old-v:old+v;
        d.word[i++]=sum;
        v=Minus?(old<v):(sum<old);
    }
}
template<bool Minus=false>
inline void term(Distance& d,u32 shift,u64 v) {
    const u32 i=shift/64,b=shift%64;
    limb<Minus>(d,i,v<<b);
    if(b) limb<Minus>(d,i+1,v>>(64-b));
}
inline void axis(Distance& d,float x,float q) {
    const Atom a(x),b(q);
    term(d,2*a.exp,a.mant*a.mant);
    term(d,2*b.exp,b.mant*b.mant);
    const u64 cross=2*a.mant*b.mant;
    if(a.sign==b.sign) term<true>(d,a.exp+b.exp,cross);
    else term(d,a.exp+b.exp,cross);
}
inline Distance exact(Point a,Point q) {
    Distance d;
    axis(d,a.x,q.x);axis(d,a.y,q.y);axis(d,a.z,q.z);
    return d;
}
inline bool filtered_environment() {
    if(FLT_EVAL_METHOD!=0 || std::fegetround()!=FE_TONEAREST) return false;
#if defined(__SSE__)
    // Non-nearest SIMD rounding, flush-to-zero or denormals-are-zero.
    if(_mm_getcsr() & ((3u<<13)|(1u<<15)|(1u<<6))) return false;
#endif
    return true;
}
template<bool Track>
inline Hit exact_scan(View p,Point q,u32 n,Stats* s) {
    Hit h;
    for(u32 i=0;i<n;++i) {
        validate(p[i]);
        const auto d=exact(p[i],q);
        if constexpr(Track) ++s->dyadics;
        if(h.id==none || d<h.d2) h={d,i};
    }
    return h;
}
// Exact even with a denormals-are-zero SIMD flag: decode subnormal bits
// as an integer times an exact NORMAL binary64 scaling factor.
inline double widen(float x) {
    const auto b=bits(x),a=b&magnitude;
    if(a>=0x800000u) return double(x);
    return (b>>31?-1.:1.)*double(a)*0x1p-149;
}
struct Query {
    double x,y,z;
    explicit Query(Point q):x(widen(q.x)),y(widen(q.y)),z(widen(q.z)) {}
};
inline double sq(double x){return x*x;}
inline double estimate(Point a,Query q) {
    return (sq(widen(a.x)-q.x)+sq(widen(a.y)-q.y))+sq(widen(a.z)-q.z);
}
template<bool Track>
struct Best {
    Point q;
    Query center;
    View pts;
    Stats* stats;
    Hit answer;
    bool ready=false;
    double hi=std::numeric_limits<double>::infinity(),lo=hi;
    Best(View p,Point q,Stats* s):q(q),center(q),pts(p),stats(s) {}
    Distance compute(u32 i) {
        if constexpr(Track) ++stats->dyadics;
        return exact(pts[i],q);
    }
    void materialize() {
        if(!ready && answer.id!=none) {
            answer.d2=compute(answer.id);
            ready=true;
        }
    }
    void offer(u32 i,double value) {
        if(value>hi) return;
        if(value>=lo) {
            if constexpr(Track) ++stats->ambiguous;
            materialize();
            const auto candidate=compute(i);
            if(!(candidate<answer.d2 || (candidate==answer.d2 && i<answer.id))) return;
            answer.d2=candidate;
            ready=true;
        } else {
            ready=false;
        }
        answer.id=i;
        // Guard both estimates and this threshold's own rounding.
        hi=value*(1.+0x1p-46);
        lo=value*(1.-0x1p-46);
    }
    void visit(u32 i) {
        if constexpr(Track) ++stats->estimates;
        offer(i,estimate(pts[i],center));
    }
    Hit result() {materialize();return answer;}
};

// Floor a nonnegative double to the largest finite binary32 magnitude
// not larger than it, without overflowing float or flushing subnormals.
inline u32 floor_bits(double x) {
    const u64 b=std::bit_cast<u64>(x);
    const int e=int(b>>52)-1023;
    if(e>127) return maxfinite;
    if(e>=-126) return (u32(e+127)<<23)|(u32(b>>29)&0x7fffffu);
    if(e<-149) return 0;
    const u64 mant=(b&((u64(1)<<52)-1))|(u64(1)<<52);
    return u32(mant >> (-e-97));
}
struct Range {
    u32 mask,lo,width;
    Range(float center,double r) {
        const double x=std::abs(widen(center));
        const bool one_side=(r<x);
        const u32 sign=one_side?(bits(center)&0x80000000u):0;
        mask=one_side?UINT32_MAX:magnitude;
        lo=one_side?(floor_bits(x-r)|sign):0;
        width=(floor_bits(x+r)|sign)-lo;
    }
    bool contains(float v) const {return ((bits(v)&mask)-lo)<=width;}
};
struct Envelope {
    Range x,y,z;
    Envelope(Point q,double radius):x(q.x,radius),y(q.y,radius),z(q.z,radius) {}
};
inline Envelope bounds(Point q,double hi) {
    return Envelope(q,std::sqrt(hi)*(1.+0x1p-46));
}
#if defined(__AVX512F__)
constexpr u32 lanes=16;
using V=__m512i;
inline V load(const float* p) {return _mm512_loadu_si512(p);}
inline V fill(u32 x) {return _mm512_set1_epi32(std::bit_cast<std::int32_t>(x));}
inline V maximum(V x,V y){return _mm512_mask_max_epu32(x,0xffff,x,y);}
inline V magnitudes(V x) {return _mm512_and_si512(x,fill(magnitude));}
inline u32 above(V x,u32 y){return _mm512_cmpgt_epu32_mask(x,fill(y));}
inline u32 screen(V x,const Range& r,u32 keep) {
    const V offset=_mm512_sub_epi32(_mm512_and_si512(x,fill(r.mask)),fill(r.lo));
    return _mm512_mask_cmple_epu32_mask(__mmask16(keep),offset,fill(r.width));
}
#elif defined(__AVX2__)
constexpr u32 lanes=8;
using V=__m256i;
inline V load(const float* p) {return _mm256_loadu_si256(reinterpret_cast<const V*>(p));}
inline V fill(u32 x) {return _mm256_set1_epi32(std::bit_cast<std::int32_t>(x));}
inline V maximum(V x,V y){return _mm256_max_epu32(x,y);}
inline V magnitudes(V x) {return _mm256_and_si256(x,fill(magnitude));}
inline u32 above(V x,u32 y) {
    auto bias=fill(0x80000000u);
    const V cmp=_mm256_cmpgt_epi32(_mm256_xor_si256(x,bias),_mm256_xor_si256(fill(y),bias));
    return u32(_mm256_movemask_ps(_mm256_castsi256_ps(cmp)));
}
inline u32 screen(V x,const Range& r,u32 keep) {
    const V offset=_mm256_sub_epi32(_mm256_and_si256(x,fill(r.mask)),fill(r.lo));
    return keep & ~above(offset,r.width);
}
#endif

template<bool Track,u32 Ahead=512>
inline Hit search(View p,Point q,Stats* s) {
    const auto n=input(p,q);
    if(!filtered_environment()) return exact_scan<Track>(p,q,n,s);
    Best<Track> best(p,q,s);
    u32 i=0;
    for(;i<std::min(n,32u);++i) {validate(p[i]);best.visit(i);}
    if(i==n) return best.result();
    auto box=bounds(q,best.hi);
#if defined(__AVX512F__) || defined(__AVX2__)
    V check=fill(0);
    for(;i+lanes<=n;i+=lanes) {
#if defined(__GNUC__) || defined(__clang__)
        if constexpr(Ahead) if(i+Ahead<n) {
            __builtin_prefetch(p.x.data()+i+Ahead);
            __builtin_prefetch(p.y.data()+i+Ahead);
            __builtin_prefetch(p.z.data()+i+Ahead);
        }
#endif
        const auto x=load(p.x.data()+i),y=load(p.y.data()+i),z=load(p.z.data()+i);
        check=maximum(check,maximum(magnitudes(x),maximum(magnitudes(y),magnitudes(z))));
        auto mask=screen(x,box.x,(1u<<lanes)-1u);
        mask=screen(y,box.y,mask);
        mask=screen(z,box.z,mask);
        if(!mask) continue;
        const auto old=best.answer.id;
        do {
            const auto k=i+u32(std::countr_zero(mask));
            validate(p[k]); // also protect any surviving malformed lane
            best.visit(k);
            mask&=mask-1;
        } while(mask);
        if(best.answer.id!=old) box=bounds(q,best.hi);
    }
    if(above(check,maxfinite)) invalid();
#endif
    for(;i<n;++i) {
        const auto a=p[i];
        validate(a);
        if(!box.x.contains(a.x) || !box.y.contains(a.y) || !box.z.contains(a.z)) continue;
        const auto old=best.answer.id;
        best.visit(i);
        if(best.answer.id!=old) box=bounds(q,best.hi);
    }
    return best.result();
}
} // namespace detail
inline Hit nearest(View p,Point q,Stats* stats=nullptr) {
    return stats ? detail::search<true>(p,q,stats) : detail::search<false>(p,q,nullptr);
}
} // namespace xnn::binary32
