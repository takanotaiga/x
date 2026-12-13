// Compile this file twice, with distinct compiler flags, but the SAME
// xnn::Point and xnn::Hit definitions. ISA-specific implementations are
// intentionally private to this translation unit. No copies of input sites.
#define XNN_RAW_TYPES_ONLY
#include "cross.hpp"
#include <cstddef>
#include <cstring>
#include <span>

namespace {
namespace xnn { using namespace ::xnn; }
#include "one_shot.hpp"
#include "raw_scan.hpp"
#include "raw_pairs.hpp"

using namespace cross;
template<unsigned G,unsigned A,bool M=false>
Hit stripe(const Sites& p,Point q) {
    return xnn::stream::impl::window<false,G,A,M>(p,q,nullptr);
}
Hit partial(const Sites& p,Point q) {
    xnn::raw::check(p,q);
    Hit h;
    for (xnn::u32 i=0;i<p.size();++i) {
        const auto a=p[i];
        xnn::validate(a);
        auto d=xnn::square(xnn::i64(a.x)-q.x);
        if(d>h.d2) continue;
        d+=xnn::square(xnn::i64(a.y)-q.y);
        if(d>h.d2) continue;
        h.offer(d+xnn::square(xnn::i64(a.z)-q.z),i);
    }
    return h;
}

#if defined(__AVX512F__) && defined(__AVX512VL__)
constexpr const char* isa="AVX512F+VL";
#elif defined(__AVX2__) && !defined(__AVX512F__)
constexpr const char* isa="AVX2";
#else
#error "compile once for AVX2 and once for AVX-512F+VL"
#endif
constexpr Kernel entries[]={
    {isa,"window",stripe<4,256>},
    {isa,"raw",xnn::raw::full},
    {isa,"raw-pf",xnn::raw::scan<true,256>},
    {isa,"raw512",xnn::raw::scan<true,512>},
    {isa,"raw1024",xnn::raw::scan<true,1024>},
    {isa,"partial",partial},
#if defined(__AVX512F__)
    {isa,"mask3-512",stripe<3,512>},
    {isa,"min3-512",stripe<3,512,true>},
#ifdef XNN_STREAM8
    {isa,"stream8",[](const Sites& p,Point q) {
        return xnn::stream::impl::window<false,4,128,false,8>(p,q,nullptr);
    }},
    {isa,"raw8x16",xnn::raw::scan<true,128,8,1>},
    {isa,"raw8x64",xnn::raw::scan<true,128,8,4>},
#endif
#else
    {isa,"pairs",xnn::raw::pairs<false>},
    {isa,"pairs-pf",xnn::raw::pairs<true>},
#endif
};
}
#if defined(__AVX512F__)
std::span<const cross::Kernel> cross::kernels512() {return entries;}
#else
std::span<const cross::Kernel> cross::kernels2() {return entries;}
#endif
