#pragma once
// SHA-NI, one digest per invocation. No full-size copy or source mutation.
// The original scalar implementation acts as an independent test oracle.
#include "binary32.hpp"
#include <array>
#include <cstring>
#include <string_view>
#if !defined(__SHA__) || !defined(__SSSE3__)
#error "This isolated study requires x86 SHA-NI and SSSE3"
#endif
namespace ply27 {
using namespace xnn::binary32;
using Digest=std::array<u32,8>;
inline Digest sha256(std::string_view bytes) {
    constexpr u32 k[]={
        0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
        0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
        0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
        0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
        0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
        0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
        0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
        0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};
    // Intel SHA256RNDS2 lane order: low to high F,E,B,A and H,G,D,C.
    __m128i a=_mm_set_epi32(0x6a09e667,0xbb67ae85,0x510e527f,0x9b05688c);
    __m128i b=_mm_set_epi32(0x3c6ef372,0xa54ff53a,0x1f83d9ab,0x5be0cd19);
    auto compress=[&](const char* source) {
        const auto old_a=a,old_b=b;
        __m128i v[4];
        const auto flip=_mm_setr_epi8(3,2,1,0,7,6,5,4,11,10,9,8,15,14,13,12);
        for(int t=0;t<4;++t)
            v[t]=_mm_shuffle_epi8(_mm_loadu_si128(reinterpret_cast<const __m128i*>(source+16*t)),flip);
        for(int r=0;r<16;++r) {
            const auto j=r&3;
            if(r>=4) {
                auto p=_mm_sha256msg1_epu32(v[j],v[(j+1)&3]);
                p=_mm_add_epi32(p,_mm_alignr_epi8(v[(j+3)&3],v[(j+2)&3],4));
                v[j]=_mm_sha256msg2_epu32(p,v[(j+3)&3]);
            }
            auto z=_mm_add_epi32(v[j],_mm_loadu_si128(reinterpret_cast<const __m128i*>(k+4*r)));
            b=_mm_sha256rnds2_epu32(b,a,z);
            a=_mm_sha256rnds2_epu32(a,b,_mm_shuffle_epi32(z,0x0e));
        }
        a=_mm_add_epi32(a,old_a); b=_mm_add_epi32(b,old_b);
    };
    u64 bits=u64(bytes.size())*8;
    while(bytes.size()>=64) {compress(bytes.data());bytes.remove_prefix(64);}
    char tail[128]{};
    if(!bytes.empty()) std::memcpy(tail,bytes.data(),bytes.size());
    tail[bytes.size()]=char(0x80);
    const int n=bytes.size()<56?64:128;
    for(int j=0;j<8;++j) tail[n-1-j]=char(bits>>(8*j));
    compress(tail);
    if(n==128) compress(tail+64);
    const auto x=std::bit_cast<std::array<u32,4>>(a),y=std::bit_cast<std::array<u32,4>>(b);
    return {x[3],x[2],y[3],y[2],x[1],x[0],y[1],y[0]};
}
} // namespace ply27
