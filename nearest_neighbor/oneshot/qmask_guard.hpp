#pragma once
// Optional checked Q=16 AVX-512 path. No changes to QMask or default dispatch.
#include "qmask.hpp"
#if !defined(__AVX512F__)
#error "The optional QMask failover experiment requires AVX-512F"
#endif
namespace xnn::micro::guard {
using Batch=Answers<16>;
using Request=Queries<16>;

struct Trace {
    u64 admitted=0,seed=0,screened=0,pairs=0,builds=0,nonempty=0;
    u64 tiles=0,grouped=0,tail=0,stripes=0,wide_groups=0,wide_stripes=0;
    u32 trigger=none,transfer=none,max_debt=0;
    Batch prefix{};
    u64 sparse_exact() const { return 4*(stripes-wide_stripes); }
    u64 scalar_exact() const { return 16*(seed+tail)+pairs+sparse_exact(); }
    u64 vector_exact() const { return 64*wide_groups; }
    // A trace is reset at entry. Only successful calls have final counts.
    void admit(u32 first,u32 n) {
        if(first!=admitted) throw std::logic_error("non-contiguous admission");
        admitted+=n;
    }
};
namespace detail {
using stream::impl::Raw;
using stream::impl::Envelope;
using stream::impl::Validator;
using stream::impl::floor_radius;
using V=__m512i;
using micro::impl::Map;

// Checked before entry at tile granularity. Each vector product consumes
// the even 32-bit lanes and produces eight signed 64-bit squares.
struct Direct {
    V ax,ay,az;
    explicit Direct(Point q):
        ax(stream::impl::pattern(q.x,q.y,q.z)),
        ay(stream::impl::pattern(q.y,q.z,q.x)),
        az(stream::impl::pattern(q.z,q.x,q.y)) {}

    template<int D>
    static V term(V a,V b) {
        const auto order=_mm512_setr_epi32(D,D,D+3,D+3,D+6,D+6,D+9,D+9,
                                            D+12,D+12,D+15,D+15,D+18,D+18,D+21,D+21);
        const auto x=_mm512_permutex2var_epi32(a,order,b);
        return _mm512_maskz_mul_epi32(255,x,x);
    }
    template<int I>
    static V norm(V a,V b) {
        return _mm512_add_epi64(_mm512_add_epi64(term<I>(a,b),term<I+1>(a,b)),term<I+2>(a,b));
    }
    void packet(const Raw& r,u32 id,Hit& best) const {
        const auto a=_mm512_sub_epi32(r.a,ax);
        const auto b=_mm512_sub_epi32(r.b,ay);
        const auto c=_mm512_sub_epi32(r.c,az);
        const auto lo=norm<0>(a,b),hi=norm<8>(b,c);
        const auto d=_mm512_mask_min_epi64(lo,255,lo,hi);
        const auto limit=_mm512_set1_epi64(best.d2);
        // Equal distance can only improve an ID >= this packet's base.
        if(!_mm512_cmplt_epi64_mask(d,limit) &&
           (best.id<id || !_mm512_cmpeq_epi64_mask(d,limit))) return;
        const auto value=_mm512_reduce_min_epi64(d);
        const auto target=_mm512_set1_epi64(value);
        const unsigned m=u32(_mm512_cmpeq_epi64_mask(lo,target)) |
                         (u32(_mm512_cmpeq_epi64_mask(hi,target))<<8);
        best.offer(value,id+u32(std::countr_zero(m)));
    }
};

inline u64 stripes(const Raw (&block)[4],const Envelope& env) {
    __mmask16 a=0xffff,b=0xffff,c=0xffff;
    for(const auto& r:block) {
        a=_mm512_mask_cmp_epu32_mask(a,_mm512_sub_epi32(r.a,env.a),env.r,_MM_CMPINT_GT);
        b=_mm512_mask_cmp_epu32_mask(b,_mm512_sub_epi32(r.b,env.b),env.r,_MM_CMPINT_GT);
        c=_mm512_mask_cmp_epu32_mask(c,_mm512_sub_epi32(r.c,env.c),env.r,_MM_CMPINT_GT);
    }
    const u64 t=~(u64(a)|(u64(b)<<16)|(u64(c)<<32));
    return t&(t>>1)&(t>>2)&0x249249249249ull;
}

// Start at an exact prefix boundary 32 mod 64. End the first (possibly
// partial) tile where the clean scan does. No reseed or prefix admission.
template<bool Audit>
void suffix(Sites p,const Request& q,Batch& h,u32 base,Trace* tr) {
    const auto n=u32(p.size());
    constexpr u32 tile=2048;
    const auto stop=base+((n-base)/64)*64;
    for(;base<stop;) {
        const auto end=std::min(base+tile-(base-32)%tile,stop);
        Validator val;
        for(u32 i=base;i<end;i+=16) val.push(Raw(p.data()+i));
        val.check();
        if constexpr(Audit) {
            tr->admit(base,end-base);
            ++tr->tiles;
            tr->grouped+=end-base;
        }
        for(u32 j=0;j<16;++j) {
            auto best=h[j];
            const auto a=q[j];
            const Direct direct(a);
            Envelope env(a,floor_radius(best.d2));
            for(u32 i=base;i<end;i+=64) {
                const auto* site=p.data()+i;
                const Raw block[]={Raw(site),Raw(site+16),Raw(site+32),Raw(site+48)};
                u64 m=stripes(block,env);
                if(!m) continue;
                const auto old=best.d2;
                const auto k=std::popcount(m);
                if constexpr(Audit) tr->stripes+=k;
                // Four candidates per stripe; one complete group takes
                // eight vectors of eight exact distances. Fixed work rule.
                if(4*k>8) {
                    if constexpr(Audit) { ++tr->wide_groups; tr->wide_stripes+=k; }
                    for(u32 lane=0;lane<4;++lane) direct.packet(block[lane],i+16*lane,best);
                } else {
                    do {
                        const auto id=i+u32(std::countr_zero(m))/3;
                        for(u32 b=0;b<4;++b) best.offer(squared(p[id+b*16],a),id+b*16);
                        m&=m-1;
                    } while(m);
                }
                if(best.d2<old) env=Envelope(a,floor_radius(best.d2));
            }
            h[j]=best;
        }
        base=end;
    }
    micro::impl::dense<false>(p,q,h,base,n,nullptr);
    if constexpr(Audit) { tr->admit(base,n-base); tr->tail=n-base; }
}

struct Budget {
    u32 debt=0, previous=512, next=none;
    template<bool Audit>
    void charge(u32 end,u32 pairs,Trace* tr) {
        if constexpr(Audit) { tr->pairs+=pairs; ++tr->nonempty; }
        if(next!=none) return; // align to the clean boundary even if later masks are empty
        const auto elapsed=end-previous;
        debt=debt>elapsed?debt-elapsed+pairs:pairs;
        previous=end;
        if constexpr(Audit) tr->max_debt=std::max(tr->max_debt,debt);
        if(debt>1024) {
            next=end+((32u-end)&63u);
            if constexpr(Audit) tr->trigger=end;
        }
    }
};

template<bool Switch,bool Audit>
Batch solve(Sites p,const Request& q,Trace* tr) {
    if constexpr(Audit) *tr={};
    micro::impl::check(p,q);
    const auto n=u32(p.size());
    u32 i=std::min(n,Switch?512u:32u);
    Batch h{};
    micro::impl::dense<false>(p,q,h,0,i,nullptr);
    if constexpr(Audit) { tr->admit(0,i); tr->seed=i; }
    if(i==n) return h;
    if constexpr(!Switch) {
        suffix<Audit>(p,q,h,i,tr);
    } else {
        Map map;
        Budget budget;
        for(u32 stop:{8192u,65536u,n}) {
            const u32 end=std::min(stop,n);
            if(i==end) break;
            map.build(q,h);
            if constexpr(Audit) ++tr->builds;
            while(i+16<=end) {
                const Raw r(p.data()+i);
                Validator val;
                val.push(r);
                val.check();
                if constexpr(Audit) { tr->admit(i,16); tr->screened+=16; }
                const auto m=map.lookup16(r);
                auto live=u32(_mm512_test_epi32_mask(m,m));
                if(live) {
                    u32 flags[16];
                    _mm512_storeu_si512(flags,m);
                    u32 pairs=0;
                    do {
                        const auto k=std::countr_zero(live);
                        pairs+=std::popcount(flags[k]);
                        micro::impl::refine<false>(p[i+k],i+k,flags[k],q,h,nullptr);
                        live&=live-1;
                    } while(live);
                    budget.charge<Audit>(i+16,pairs,tr);
                }
                i+=16;
                if(i==budget.next && i<n) {
                    if constexpr(Audit) { tr->transfer=i; tr->prefix=h; }
                    suffix<Audit>(p,q,h,i,tr);
                    return h;
                }
            }
            // Only a terminal phase can have a short packet. It pays the
            // same accounting; no suffix remains if it triggers at EOF.
            const auto tail=i;
            u32 pairs=0;
            for(;i<end;++i) {
                validate(p[i]);
                const auto bits=map.lookup(p[i]);
                pairs+=std::popcount(bits);
                micro::impl::refine<false>(p[i],i,bits,q,h,nullptr);
            }
            if constexpr(Audit) { tr->admit(tail,i-tail); tr->screened+=i-tail; }
            if(pairs) budget.charge<Audit>(i,pairs,tr);
        }
    }
    return h;
}
} // namespace detail

inline Batch dense_safe(Sites p,const Request& q,Trace* tr=nullptr) {
    return tr?detail::solve<false,true>(p,q,tr):detail::solve<false,false>(p,q,nullptr);
}
inline Batch failover(Sites p,const Request& q,Trace* tr=nullptr) {
    return tr?detail::solve<true,true>(p,q,tr):detail::solve<true,false>(p,q,nullptr);
}
} // namespace xnn::micro::guard
