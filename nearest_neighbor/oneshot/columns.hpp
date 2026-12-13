#pragma once
#include "exact_nn.hpp"
#include <span>

// Standalone column-native 3-D exact one-shot API. No AoS conversion.
namespace xnn::columns {
using Column=std::span<const i32>;
struct View {
    Column x,y,z;
    u32 count() const {
        if(x.size()!=y.size() || x.size()!=z.size()) throw std::invalid_argument("unequal column lengths");
        if(x.size()>(1u<<29)) throw std::length_error("at most 2^29 sites");
        return u32(x.size());
    }
    Point at(u32 i) const {return {x[i],y[i],z[i]};}
};
struct Result {
    // (high << 64) + low. A finite hit uses at most two high bits.
    u64 low=UINT64_MAX;
    u32 high=UINT32_MAX,id=none;
    friend bool operator==(Result,Result)=default;
    void consider(u32 hi,u64 lo,u32 i) {
        if(hi<high || (hi==high && (lo<low || (lo==low && i<id)))) {
            low=lo; high=hi; id=i;
        }
    }
    void offer(Point p,Point q,u32 i) {
        auto term=[](i32 a,i32 b) {
            // Unsigned modular subtraction and multiplication compute the
            // true square: |a-b| <= 2^32-1, hence each term fits in u64.
            u64 delta=u64(i64(a)-b);
            return delta*delta;
        };
        u64 a=term(p.x,q.x),b=term(p.y,q.y),c=term(p.z,q.z);
        u64 ab=a+b,total=ab+c;
        consider(u32(ab<a)+u32(total<ab),total,i);
    }
};
// Logical first-stage coordinate tests and secondary/tertiary values
// requested. Not a count of bytes transferred or physical cache misses.
struct Counts { u64 first=0,second=0,third=0,full=0; };
namespace impl {
inline u32 radius(const Result& h) {
    if(h.high) return UINT32_MAX;
    u64 r=std::min<u64>(UINT32_MAX,u64(std::sqrt(double(h.low))));
    while(r*r>h.low) --r;
    while(r<UINT32_MAX && (r+1)*(r+1)<=h.low) ++r;
    return u32(r);
}
struct Range {
    i32 lo;
    u32 width;
    Range(i32 center,u32 r) {
        lo=i32(std::max<i64>(INT32_MIN,i64(center)-r));
        width=u32(std::min<i64>(INT32_MAX,i64(center)+r)-lo);
    }
    bool admits(i32 x) const {return u32(x)-u32(lo)<=width;}
};
#if defined(__AVX512F__)
constexpr u32 W=16;
struct Screen {
    __m512i lo,width;
    explicit Screen(Range b) : lo(_mm512_set1_epi32(b.lo)),
        width(_mm512_set1_epi32(std::bit_cast<i32>(b.width))) {}
    u32 mask(const i32* p) const {
        auto v=_mm512_sub_epi32(_mm512_loadu_si512(p),lo);
        return _mm512_cmple_epu32_mask(v,width);
    }
};
#elif defined(__AVX2__)
constexpr u32 W=8;
struct Screen {
    __m256i lo,width;
    explicit Screen(Range b) : lo(_mm256_set1_epi32(std::bit_cast<i32>(u32(b.lo)^0x80000000u))),
        width(_mm256_set1_epi32(std::bit_cast<i32>(b.width^0x80000000u))) {}
    u32 mask(const i32* p) const {
        auto v=_mm256_sub_epi32(_mm256_loadu_si256(reinterpret_cast<const __m256i*>(p)),lo);
        auto outside=_mm256_cmpgt_epi32(v,width);
        return 255u^u32(_mm256_movemask_ps(_mm256_castsi256_ps(outside)));
    }
};
#else
constexpr u32 W=8;
struct Screen {
    Range range;
    explicit Screen(Range b):range(b){}
    u32 mask(const i32* p) const {
        u32 m=0;
        for(u32 j=0;j<W;++j) m|=u32(range.admits(p[j]))<<j;
        return m;
    }
};
#endif

// Compare the first three marginal windows on a fixed-size prefix.
// The estimate controls read order only, never pruning or output.
struct Order { unsigned a=0,b=1,c=2; };
inline Order choose(View v,Point q,u32 n,u32 r) {
    const Column col[]={v.x,v.y,v.z};
    unsigned tally[3]{};
    for(int d=0;d<3;++d) {
        const Screen test(Range(q.axis(d),r));
        for(u32 j=0;j<n;j+=W) tally[d]+=std::popcount(test.mask(col[d].data()+j));
    }
    Order o;
    if(tally[o.a]>tally[o.b]) std::swap(o.a,o.b);
    if(tally[o.b]>tally[o.c]) std::swap(o.b,o.c);
    if(tally[o.a]>tally[o.b]) std::swap(o.a,o.b);
    return o;
}
// Wave==1 is the immediate two-stage SIMD control. Larger waves first
// collect nonempty masks and prefetch only their secondary column blocks.
template<bool Track,bool Adaptive=true,u32 Wave=128,u32 Ahead=2048,bool ScalarY=false,bool Align=true,bool Branchless=true>
inline Result run(View v,Point q,Counts* stats) {
    const u32 n=v.count(),seed=std::min(64u,n);
    Result h;
    u32 i=0;
    for(;i<seed;++i) h.offer(v.at(i),q,i);
    if constexpr(Track) {
        stats->first+=n;
        stats->second+=seed; stats->third+=seed; stats->full+=seed;
    }
    if(i==n) return h;
    const Column col[]={v.x,v.y,v.z};
    u32 r=radius(h);
    const auto o=Adaptive?choose(v,q,seed,r):Order{};
    const auto *a=col[o.a].data(),*b=col[o.b].data(),*c=col[o.c].data();
    const Point target{q.axis(o.a),q.axis(o.b),q.axis(o.c)};
    if constexpr(Align) {
        // The sparsely touched second column should need no split line
        // loads. Every peeled record is still offered exactly.
        const auto gap=u32((0-std::uintptr_t(b+i))%64)/sizeof(i32);
        const u32 end=std::min<u32>(n,i+gap);
        if constexpr(Track) {
            stats->second+=end-i; stats->third+=end-i; stats->full+=end-i;
        }
        for(;i<end;++i) h.offer(v.at(i),q,i);
        r=radius(h);
    }
    Screen first(Range(target.x,r)),second(Range(target.y,r));
    static_assert(Wave && Wave<=512 && Ahead<65536);
    struct Entry {u32 pos,bits;};
    std::array<Entry,Wave> active;
    for(;i+W<=n;) {
        const u32 end=i+std::min(Wave,(n-i)/W)*W;
        u32 used=0;
        for(;i<end;i+=W) {
            if constexpr(Ahead) if(i+Ahead<n) prefetch(a+i+Ahead);
            u32 m=first.mask(a+i);
            if constexpr(Branchless) {
                // An empty mask requests only an already seeded line.
                // Overwrite unused queue slots instead of branching.
                prefetch(b+(m?i:0));
                active[used]={i,m};
                used+=m!=0;
            } else if(m) {
                if constexpr(Wave>1) prefetch(b+i);
                active[used++]={i,m};
            }
        }
        const auto before=h;
        for(u32 k=0;k<used;++k) {
            const auto pos=active[k].pos;
            u32 mask=active[k].bits;
            if constexpr(!ScalarY) {
                mask&=second.mask(b+pos);
                if constexpr(Track) stats->second+=W;
            }
            for(;mask;mask&=mask-1) {
                const auto id=pos+u32(std::countr_zero(mask));
                const auto y=b[id];
                if constexpr(ScalarY) {
                    if constexpr(Track) ++stats->second;
                    if(!Range(target.y,r).admits(y)) continue;
                }
                h.offer({a[id],y,c[id]},target,id);
                if constexpr(Track) {++stats->third; ++stats->full;}
            }
        }
        if(h!=before) {
            r=radius(h);
            first=Screen(Range(target.x,r));
            second=Screen(Range(target.y,r));
        }
    }
    if constexpr(Track) {
        stats->second+=n-i;stats->third+=n-i;stats->full+=n-i;
    }
    for(;i<n;++i) h.offer(v.at(i),q,i);
    return h;
}
} // namespace impl
inline Result nearest(View v,Point q,Counts* counts=nullptr) {
    return counts?impl::run<true>(v,q,counts):impl::run<false>(v,q,nullptr);
}
} // namespace xnn::columns
