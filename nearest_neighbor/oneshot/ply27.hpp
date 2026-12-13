#pragma once
// Optional research fixture; NOT a general PLY decoder. This is a
// query-first API for the precise schema described in FUSED32.md.
#include "ply27_sha.hpp"
#include "trusted32_controls.hpp"
#include <charconv>
#include <memory>
#if !defined(__AVX512VBMI__) || !defined(__AVX512DQ__)
#error "Requires AVX512VBMI and AVX512DQ"
#endif
namespace ply27 {
static_assert(std::endian::native==std::endian::little);
constexpr u32 stride=27;
constexpr u32 cap=10u<<20;
constexpr u32 tile=2048;
using Skip=std::array<u32,21>;
enum class Mode { fused4, full16, cube16, partial, cols_full, cols_rivet, cols_cube, tile_full };
[[noreturn]] inline void bad() {throw std::invalid_argument("invalid PLY27 fixture");}
struct Input {
    const char* data;
    u32 rows;
    const char* at(u32 i) const {return data+std::size_t(i)*stride;}
    Point row(u32 i) const {
        std::array<float,3> v;
        std::memcpy(v.data(),at(i),12);
        return {v[0],v[1],v[2]};
    }
};
inline Input validate(std::string_view bytes,const Digest& expected,Point q,const Skip& skip) {
    if(bytes.empty() || bytes.size()>cap || sha256(bytes)!=expected) bad();
    detail::validate(q);
    if(!detail::filtered_environment()) bad();
    auto header=bytes.substr(0,4096);
    auto line=[&]{
        auto i=header.find('\n');
        if(i==header.npos) bad();
        auto s=header.substr(0,i);
        header.remove_prefix(i+1);
        return s;
    };
    if(line()!="ply" || line()!="format binary_little_endian 1.0") bad();
    auto e=line();
    while(e.starts_with("comment ")) e=line();
    constexpr std::string_view vertex="element vertex ";
    if(!e.starts_with(vertex)) bad();
    e.remove_prefix(vertex.size());
    u32 rows=0;
    auto [p,err]=std::from_chars(e.data(),e.data()+e.size(),rows);
    if(err!=std::errc() || p!=e.data()+e.size() || rows<=skip.size() || rows>cap/stride) bad();
    constexpr std::string_view schema[]={
        "property float x","property float y","property float z",
        "property uchar red","property uchar green","property uchar blue",
        "property float nx","property float ny","property float nz","end_header"};
    for(auto s:schema) if(line()!=s) bad();
    const auto* data=header.data();
    if(std::size_t(data-bytes.data())+std::size_t(rows)*stride!=bytes.size()) bad();
    for(u32 i=0;i<skip.size();++i) {
        if(skip[i]>=rows || (i && skip[i-1]>=skip[i])) bad();
    }
    Input in{data,rows};
    // Excluded sites still participate in validation, even after zero hits.
    for(auto s:skip) detail::validate(in.row(s));
    return in;
}
template<class F>
inline void retained(u32 n,const Skip& skip,F visit) {
    u32 first=0;
    for(u32 i:skip) {if(first<i) visit(first,i);first=i+1;}
    if(first<n) visit(first,n);
}

// Two overlapping loads are entirely inside exactly four 27-byte
// records. A byte selection returns X0..3, Y0..3, Z0..3, X0..3.
using V=__m512i;
inline V unpack4(const char* p) {
    constexpr auto perm=[]{
        std::array<unsigned char,64> ix{};
        for(int i=0;i<64;++i) {
            const auto off=(i/4%4)*stride+(i/16%3)*4+(i%4);
            ix[i]=static_cast<unsigned char>(off<64?off:64+(off-44));
        }
        return ix;
    }();
    return _mm512_permutex2var_epi8(_mm512_loadu_si512(p),
            _mm512_loadu_si512(perm.data()),_mm512_loadu_si512(p+44));
}
inline void finite(V v) {
    if(detail::above(detail::magnitudes(v),detail::maxfinite)) detail::invalid();
}
struct XYZ {V x,y,z;};
inline XYZ unpack16(const char* p) {
    const auto a=unpack4(p),b=unpack4(p+4*stride);
    const auto c=unpack4(p+8*stride),d=unpack4(p+12*stride);
    auto ab=_mm512_maskz_shuffle_i32x4(0xffff,a,b,_MM_SHUFFLE(1,0,1,0));
    auto cd=_mm512_maskz_shuffle_i32x4(0xffff,c,d,_MM_SHUFFLE(1,0,1,0));
    auto ef=_mm512_maskz_shuffle_i32x4(0xffff,a,b,_MM_SHUFFLE(2,2,2,2));
    auto gh=_mm512_maskz_shuffle_i32x4(0xffff,c,d,_MM_SHUFFLE(2,2,2,2));
    auto x=_mm512_maskz_shuffle_i32x4(0xffff,ab,cd,_MM_SHUFFLE(2,0,2,0));
    auto y=_mm512_maskz_shuffle_i32x4(0xffff,ab,cd,_MM_SHUFFLE(3,1,3,1));
    auto z=_mm512_maskz_shuffle_i32x4(0xffff,ef,gh,_MM_SHUFFLE(2,0,2,0));
    if(detail::above(detail::maximum(detail::magnitudes(x),detail::maximum(
        detail::magnitudes(y),detail::magnitudes(z))),detail::maxfinite)) detail::invalid();
    return {x,y,z};
}

// Same binary64 overlap interval as binary32.hpp. Materialize exact
// distances on overlap or final output only, referencing original rows.
struct Best {
    Input in;
    Point q;
    detail::Query center;
    Hit h;
    bool ready=false;
    double hi=std::numeric_limits<double>::infinity(),lo=hi;
    Best(Input in_,Point q_):in(in_),q(q_),center(q_) {}
    Distance exact(u32 i) const {return detail::exact(in.row(i),q);}
    void materialize() {if(!ready) {h.d2=exact(h.id);ready=true;}}
    void offer(u32 i,double d) {
        if(d>hi) return;
        if(d>=lo) {
            materialize();
            const auto value=exact(i);
            if(!(value<h.d2 || (value==h.d2 && i<h.id))) return;
            h.d2=value;
        } else ready=false;
        h.id=i;
        hi=d*(1.+0x1p-46);lo=d*(1.-0x1p-46);
    }
    void one(u32 i) {
        auto p=in.row(i);detail::validate(p);
        double d=detail::sq(double(p.x)-center.x);
        if(d>hi) return;
        d+=detail::sq(double(p.y)-center.y);
        if(d>hi) return;
        offer(i,d+detail::sq(double(p.z)-center.z));
    }
    void candidates(u32 start,u32 mask) {
        for(;mask;mask&=mask-1) {
            const auto i=start+u32(std::countr_zero(mask));
            offer(i,detail::estimate(in.row(i),center));
        }
    }
};
using Window=trusted::impl::Window;
struct Limits {
    controls::Tight x,y,z;
    Limits(detail::Query c,double r):x(c.x,r),y(c.y,r),z(c.z,r) {}
    static Limits from(const Best& b) {return {b.center,trusted::impl::radius(b.hi)};}
    static __m512 pattern(float x,float y,float z) {
        return _mm512_set_ps(x,x,x,x,z,z,z,z,y,y,y,y,x,x,x,x);
    }
    u32 mask(V v) const {
        const auto a=_mm512_castsi512_ps(v);
        u32 m=_mm512_cmp_ps_mask(a,pattern(x.lo,y.lo,z.lo),_CMP_GE_OQ);
        m=_mm512_mask_cmp_ps_mask(__mmask16(m),a,pattern(x.hi,y.hi,z.hi),_CMP_LE_OQ);
        return (m&(m>>4)&(m>>8))&15;
    }
};
template<int Half>
inline void distances(Best& b,u32 i,XYZ v) {
    namespace wide=xnn::binary32::controls::wide;
    auto f=[](V z){return _mm512_maskz_extractf32x8_ps(0xff,_mm512_castsi512_ps(z),Half);};
    auto xy=wide::plus(wide::sqd(f(v.x),b.center.x),wide::sqd(f(v.y),b.center.y));
    auto d=wide::plus(xy,wide::sqd(f(v.z),b.center.z));
    auto mask=wide::keep(d,b.hi);
    if(mask) {
        const auto values=std::bit_cast<std::array<double,8>>(d);
        do {
            auto k=u32(std::countr_zero(mask));
            b.offer(i+8*Half+k,values[k]);
            mask&=mask-1;
        }while(mask);
    }
}
template<Mode M>
inline Hit direct(Input in,Point q,const Skip& skip) {
    Best best(in,q);
    retained(in.rows,skip,[&](u32 i,u32 end){
        if constexpr(M==Mode::full16) {
            for(;i+16<=end;i+=16) {
                const auto v=unpack16(in.at(i));
                distances<0>(best,i,v);distances<1>(best,i,v);
            }
        }
        if constexpr(M==Mode::fused4 || M==Mode::cube16) {
            if(best.h.id==none) best.one(i++);
            auto w=Limits::from(best);
            constexpr u32 lanes=M==Mode::fused4?4:16;
            for(;i+lanes<=end;i+=lanes) {
                u32 mask=0;
                if constexpr(M==Mode::fused4) {
                    auto v=unpack4(in.at(i));finite(v);
                    mask=w.mask(v);
                } else {
                    auto v=unpack16(in.at(i));
                    mask=w.x.test(v.x)&w.y.test(v.y)&w.z.test(v.z);
                }
                if(!mask) continue;
                auto before=best.h.id;
                best.candidates(i,mask);
                if(before!=best.h.id) w=Limits::from(best);
            }
        }
        for(;i<end;++i) best.one(i);
    });
    best.materialize();
    return best.h;
}

template<Mode M>
inline Hit via_columns(Input in,Point q,const Skip& skip) {
    const auto n=in.rows-u32(skip.size());
    constexpr bool tiled=M==Mode::tile_full;
    const u32 capacity=tiled?std::min(tile,n):n;
    auto storage=std::make_unique_for_overwrite<float[]>(3*capacity);
    float* x=storage.get();float* y=x+capacity;float* z=y+capacity;
    Hit best;
    u32 used=0,base=0;
    auto flush=[&]{
        if(!used) return;
        View v{{x,used},{y,used},{z,used}};
        auto h=M==Mode::cols_rivet?trusted::nearest_assuming_finite(v,q):
                M==Mode::cols_cube?trusted::controls::cube<false,512>(v,q,nullptr):
                trusted::controls::simd<false,2048>(v,q,nullptr);
        h.id+=base;
        if(best.id==none || h.d2<best.d2 || (best.d2==h.d2 && h.id<best.id)) best=h;
        base+=used;
        used=0;
    };
    retained(in.rows,skip,[&](u32 i,u32 end){
        while(i<end) {
            u32 stop=i+std::min(capacity-used,end-i);
            for(;i+16<=stop;i+=16,used+=16) {
                auto v=unpack16(in.at(i));
                _mm512_storeu_si512(x+used,v.x);_mm512_storeu_si512(y+used,v.y);
                _mm512_storeu_si512(z+used,v.z);
            }
            for(;i<stop;++i,++used) {
                auto p=in.row(i);detail::validate(p);
                x[used]=p.x;y[used]=p.y;z[used]=p.z;
            }
            if(used==capacity) flush();
        }
    });
    flush();
    if(base!=n || best.id>=n) bad();
    for(u32 s:skip) if(s<=best.id) ++best.id;
    return best;
}
template<Mode M>
inline Hit first(std::string_view bytes,const Digest& expected,Point q,const Skip& skip) {
    const auto input=validate(bytes,expected,q,skip);
    if constexpr(M==Mode::cols_full || M==Mode::cols_rivet || M==Mode::cols_cube || M==Mode::tile_full)
        return via_columns<M>(input,q,skip);
    else return direct<M>(input,q,skip);
}
} // namespace ply27
