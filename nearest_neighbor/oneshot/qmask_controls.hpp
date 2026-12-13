#pragma once
// Independent exact reference and equally checked, no-build batch controls.
#include "qmask.hpp"
namespace xnn::micro::control {
template<std::size_t Q>
Answers<Q> oracle(Sites p,const Queries<Q>& q) {
    static_assert(Q>0 && Q<=16);
    if(p.size()>(1u<<29)) throw std::length_error("oracle site count");
    auto admit=[](Point s) {
        for(int d=0;d<3;++d) {
            const auto x=i64(s.axis(d));
            if(x<-536870912ll || x>=536870912ll) throw std::out_of_range("oracle coordinates");
        }
    };
    for(Point a:q) admit(a);
    for(Point s:p) admit(s);
    Answers<Q> out{};
    using Wide=unsigned __int128;
    for(u32 j=0;j<Q;++j) {
        Wide best=~Wide(0);
        for(u32 i=0;i<p.size();++i) {
            Wide d2=0;
            for(int d=0;d<3;++d) {
                const auto delta=static_cast<__int128>(p[i].axis(d))-q[j].axis(d);
                d2+=Wide(delta*delta);
            }
            // Forward scan without an equality update gives the smallest ID.
            if(d2<best) { best=d2; out[j]={i64(best),i}; }
        }
    }
    return out;
}

template<bool Count=false,std::size_t Q>
Answers<Q> scalar(Sites p,const Queries<Q>& q,Work* w=nullptr) {
    impl::check(p,q);
    Answers<Q> h{};
    if constexpr(Count) w->sites+=p.size();
    for(u32 i=0;i<p.size();++i) {
        const auto a=p[i];
        validate(a);
        for(u32 j=0;j<Q;++j) {
            auto d=square(i64(a.x)-q[j].x);
            if(d>h[j].d2) continue;
            d+=square(i64(a.y)-q[j].y);
            if(d>h[j].d2) continue;
            if constexpr(Count) ++w->exact;
            h[j].offer(d+square(i64(a.z)-q[j].z),i);
        }
    }
    return h;
}

#if defined(__AVX512F__)
// The tile stays in its original order. Validate once per tile, then scan
// it for every query, retaining the live envelope across tile boundaries.
// G=1 tests exact individual cubes. G=4 includes the cross-block stripe
// combinations (safe false positives) in the one-shot window method.
template<u32 G,bool Count=false,std::size_t Q>
Answers<Q> tiled(Sites p,const Queries<Q>& q,Work* w=nullptr) {
    static_assert(G==1 || G==4);
    using stream::impl::Raw;
    using stream::impl::Envelope;
    using stream::impl::Validator;
    using stream::impl::floor_radius;
    impl::check(p,q);
    Answers<Q> h{};
    const u32 n=u32(p.size());
    if constexpr(Count) w->sites+=n;
    u32 base=std::min(n,32u);
    impl::dense<Count>(p,q,h,0,base,w);
    constexpr u32 span=16*G,tile=2048;
    const auto stop=base+(n-base)/span*span;
    if constexpr(Count) w->box_inputs+=u64(stop-base)*Q;
    for(;base<stop;) {
        const auto end=std::min(base+tile,stop);
        Validator val;
        for(u32 i=base;i<end;i+=16) val.push(Raw(p.data()+i));
        val.check();
        for(u32 j=0;j<Q;++j) {
            auto best=h[j];
            const auto a=q[j];
            Envelope env(a,floor_radius(best.d2));
            for(u32 i=base;i<end;i+=span) {
                u64 m;
                if constexpr(G==1) m=env.survivors(Raw(p.data()+i));
                else {
                    __mmask16 ma=0xffff,mb=0xffff,mc=0xffff;
                    for(u32 k=0;k<G;++k) {
                        const Raw r(p.data()+i+16*k);
                        ma=_mm512_mask_cmp_epu32_mask(ma,_mm512_sub_epi32(r.a,env.a),env.r,_MM_CMPINT_GT);
                        mb=_mm512_mask_cmp_epu32_mask(mb,_mm512_sub_epi32(r.b,env.b),env.r,_MM_CMPINT_GT);
                        mc=_mm512_mask_cmp_epu32_mask(mc,_mm512_sub_epi32(r.c,env.c),env.r,_MM_CMPINT_GT);
                    }
                    const u64 t=~(u64(ma)|(u64(mb)<<16)|(u64(mc)<<32));
                    m=t&(t>>1)&(t>>2)&0x249249249249ull;
                }
                if(!m) continue;
                const auto old=best.d2;
                do {
                    const auto id=i+u32(std::countr_zero(m))/3;
                    for(u32 k=0;k<G;++k) best.offer(squared(p[id+k*16],a),id+k*16);
                    if constexpr(Count) w->exact+=G;
                    m&=m-1;
                } while(m);
                if(best.d2<old) env=Envelope(a,floor_radius(best.d2));
            }
            h[j]=best;
        }
        base=end;
    }
    impl::dense<Count>(p,q,h,base,n,w);
    return h;
}

// Alternative SIMD orientation: broadcast one site against up to 16
// independently tightened, closed query cubes. No query-binning overhead.
template<bool Count=false,std::size_t Q>
Answers<Q> across(Sites p,const Queries<Q>& q,Work* w=nullptr) {
    impl::check(p,q);
    const auto n=u32(p.size()),start=std::min(n,32u);
    if constexpr(Count) { w->sites+=n; w->box_inputs+=u64(n-start)*Q; }
    Answers<Q> h{};
    impl::dense<Count>(p,q,h,0,start,w);
    if(start==n) return h;
    auto x=_mm512_setzero_si512(),y=x,z=x,width=x;
    auto set=[&](u32 j) {
        const auto radius=i32(stream::impl::floor_radius(h[j].d2));
        const auto bit=__mmask16(1u<<j);
        x=_mm512_mask_set1_epi32(x,bit,q[j].x-radius);
        y=_mm512_mask_set1_epi32(y,bit,q[j].y-radius);
        z=_mm512_mask_set1_epi32(z,bit,q[j].z-radius);
        width=_mm512_mask_set1_epi32(width,bit,2*radius);
    };
    for(u32 j=0;j<Q;++j) set(j);
    constexpr auto active=__mmask16((1u<<Q)-1);
    for(u32 i=start;i<n;++i) {
        const auto s=p[i];
        validate(s);
        auto test=[&](i32 site,__m512i lo) {
            return _mm512_cmple_epu32_mask(_mm512_sub_epi32(_mm512_set1_epi32(site),lo),width);
        };
        auto pass=u32(active&test(s.x,x)&test(s.y,y)&test(s.z,z));
        while(pass) {
            const auto j=std::countr_zero(pass);
            const auto old=h[j].d2;
            h[j].offer(squared(s,q[j]),i);
            if constexpr(Count) ++w->exact;
            if(h[j].d2<old) set(j);
            pass&=pass-1;
        }
    }
    return h;
}
#endif
} // namespace xnn::micro::control
