#pragma once
// Independent reference: expand signed coordinates first, subtract as
// exact integers, then accumulate three schoolbook squares in base 2^32.
// Does not use the query filter or its signed cross-term decomposition.
#include "binary32.hpp"
namespace xnn::binary32::oracle {
using Wide=std::array<u32,9>;
using Sum=std::array<u32,18>;
inline Wide absolute(float v) {
    Wide a{};
    const u32 bits=std::bit_cast<u32>(v);
    const u32 biased=(bits>>23)&255u;
    if(biased==255u) throw std::domain_error("non-finite");
    const u32 shift=biased ? biased-1 : 0;
    const u32 significand=(bits&0x7fffffu)+(biased?8388608u:0u);
    const auto expanded=u64(significand)<<(shift%32);
    a[shift/32]=u32(expanded);
    a[shift/32+1]=u32(expanded>>32);
    return a;
}
inline Wide delta(float x,float y) {
    auto a=absolute(x),b=absolute(y);
    const bool sum=(std::bit_cast<u32>(x)^std::bit_cast<u32>(y))>>31;
    if(!sum && std::lexicographical_compare(a.rbegin(),a.rend(),b.rbegin(),b.rend()))
        std::swap(a,b);
    u64 carry=0;
    for(u32 j=0;j<9;++j) {
        const u64 z=u64(b[j])+carry;
        const u64 v=sum ? a[j]+z : a[j]-z;
        carry=sum ? v>>32 : u64(a[j])<z;
        a[j]=u32(v);
    }
    return a;
}
inline void square(Sum& d,const Wide& x) {
    for(u32 i=0;i<9;++i) if(x[i]) {
        u64 carry=0;
        for(u32 j=0;j<9;++j) {
            // (B-1)^2 + 2*(B-1) = B^2-1 with B=2^32.
            const u64 v=u64(x[i])*x[j]+d[i+j]+carry;
            d[i+j]=u32(v);
            carry=v>>32;
        }
        for(u32 k=i+9;carry;++k) {
            const u64 v=d[k]+carry;
            d[k]=u32(v);
            carry=v>>32;
        }
    }
}
inline Hit brute(View p,Point q) {
    if(p.x.size()!=p.y.size()||p.y.size()!=p.z.size()) throw std::invalid_argument("shape");
    for(auto x:{q.x,q.y,q.z}) (void)absolute(x);
    u32 id=none;
    Sum best{};
    for(u32 i=0;i<p.x.size();++i) {
        Sum d{};
        square(d,delta(p.x[i],q.x));square(d,delta(p.y[i],q.y));square(d,delta(p.z[i],q.z));
        if(id==none || std::lexicographical_compare(d.rbegin(),d.rend(),best.rbegin(),best.rend())) {
            best=d;
            id=i;
        }
    }
    Hit h;
    h.id=id;
    for(u32 j=0;j<9;++j) h.d2.word[j]=u64(best[2*j])|(u64(best[2*j+1])<<32);
    return h;
}
} // namespace xnn::binary32::oracle
