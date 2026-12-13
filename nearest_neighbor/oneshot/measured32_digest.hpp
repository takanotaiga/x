#pragma once
// Digest helper for bounded (<= 16 MiB) local inputs. No coordinates are
// written to stdout or saved as an intermediate artifact.
#include "measured32_ply.hpp"
#include <iomanip>
namespace measured {
inline std::string sha256(std::string bytes) {
    constexpr u32 k[]={
        0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
        0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
        0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
        0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
        0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
        0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
        0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
        0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};
    std::array<u32,8> state={0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
    if(bytes.size()>16*1024*1024) fail("digest size cap");
    const u64 length=bytes.size()*8;
    bytes.push_back(char(0x80));
    while(bytes.size()%64!=56) bytes.push_back(0);
    for(int j=7;j>=0;--j) bytes.push_back(char(length>>(8*j)));
    for(std::size_t off=0;off<bytes.size();off+=64) {
        u32 w[64]{};
        for(int i=0;i<64;++i)
            w[i/4]=(w[i/4]<<8)|static_cast<unsigned char>(bytes[off+i]);
        for(int i=16;i<64;++i) {
            auto x=w[i-15],y=w[i-2];
            auto s0=std::rotr(x,7)^std::rotr(x,18)^(x>>3);
            auto s1=std::rotr(y,17)^std::rotr(y,19)^(y>>10);
            w[i]=w[i-16]+s0+w[i-7]+s1;
        }
        auto [a,b,c,d,e,f,g,h]=state;
        for(int i=0;i<64;++i) {
            auto s1=std::rotr(e,6)^std::rotr(e,11)^std::rotr(e,25);
            auto t1=h+s1+((e&f)^(~e&g))+k[i]+w[i];
            auto s0=std::rotr(a,2)^std::rotr(a,13)^std::rotr(a,22);
            auto t2=s0+((a&b)^(a&c)^(b&c));
            h=g;g=f;f=e;e=d+t1;d=c;c=b;b=a;a=t1+t2;
        }
        std::array<u32,8> shifted={a,b,c,d,e,f,g,h};
        for(int i=0;i<8;++i) state[i]+=shifted[i];
    }
    std::ostringstream out;
    out<<std::hex<<std::setfill('0');
    for(auto word:state) out<<std::setw(8)<<word;
    return out.str();
}
inline void append(std::string& s,float value) {
    u32 v=std::bit_cast<u32>(value);
    for(int j=0;j<4;++j) s.push_back(char(v>>(8*j)));
}
inline std::string column_hash(View v) {
    std::string bytes;
    bytes.reserve(v.x.size()*12);
    for(auto col:{v.x,v.y,v.z}) for(auto x:col) append(bytes,x);
    return sha256(std::move(bytes));
}
inline std::string query_hash(const Split& s) {
    std::string bytes;
    for(auto q:s.query) {append(bytes,q.x);append(bytes,q.y);append(bytes,q.z);}
    return sha256(std::move(bytes));
}
} // namespace measured
