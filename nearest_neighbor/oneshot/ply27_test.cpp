// Intentional scope: synthetic correctness only. No file IO or timing path.
#include "ply27.hpp"
#include "measured32_digest.hpp"
#include "binary32_oracle.hpp"
#include <iostream>
#include <numeric>

namespace fixture {
using namespace ply27;
using Fn=Hit(*)(std::string_view,const Digest&,Point,const Skip&);
constexpr Fn methods[]={first<Mode::fused4>,first<Mode::full16>,first<Mode::cube16>,
    first<Mode::partial>,first<Mode::cols_full>,first<Mode::cols_cube>,
    first<Mode::cols_rivet>,first<Mode::tile_full>};
std::string hex(const Digest& d) {
    std::ostringstream s;
    for(auto v:d) s<<std::hex<<std::setw(8)<<std::setfill('0')<<v;
    return s.str();
}
std::string encode(const std::vector<Point>& p) {
    std::string bytes="ply\nformat binary_little_endian 1.0\ncomment synthetic\n"
        "element vertex "+std::to_string(p.size())+"\n"
        "property float x\nproperty float y\nproperty float z\nproperty uchar red\n"
        "property uchar green\nproperty uchar blue\nproperty float nx\nproperty float ny\n"
        "property float nz\nend_header\n";
    for(auto a:p) {
        for(auto f:{a.x,a.y,a.z}) measured::append(bytes,f);
        bytes.append(15,'\xff'); // ignored attributes; would be NaN if misread
    }
    return bytes;
}
void require(bool b,const char* message) {if(!b) throw std::runtime_error(message);}
void check() {
    std::mt19937_64 rng(3897401);
    auto raw=[&] {return std::bit_cast<float>(u32(rng())&0xfeffffffu);};
    auto unit=[&] {return 2*float(rng()>>40)*0x1p-24f-1;};
    auto randpoint=[&](bool broad) {return broad?Point{raw(),raw(),raw()}:Point{unit(),unit(),unit()};};
    auto digest=[&](const std::string& bytes) {
        auto d=ply27::sha256(bytes);
        require(hex(d)==measured::sha256(bytes),"independent SHA mismatch");
        return d;
    };
    require(hex(digest("abc"))=="ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad",
            "SHA known answer");
    std::string bytes;
    for(u32 i=0;i<260;++i) {digest(bytes);bytes.push_back(char(rng()));}
    require(hex(digest(std::string(1000000,'a')))=="cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0",
            "SHA long known answer");
    u32 checks=0,rejects=0;
    auto verify=[&](const std::vector<Point>& pts,const Skip& skip,Point q){
        const auto encoded=encode(pts);
        auto d=digest(encoded);
        std::vector<float> x,y,z;
        std::vector<u32> ids;
        for(u32 i=0;i<pts.size();++i) if(!std::binary_search(skip.begin(),skip.end(),i)) {
            x.push_back(pts[i].x);y.push_back(pts[i].y);z.push_back(pts[i].z);
            ids.push_back(i);
        }
        auto truth=oracle::brute({x,y,z},q);
        truth.id=ids.at(truth.id);
        for(auto method:methods) require(method(encoded,d,q,skip)==truth,"exact answer mismatch");
        ++checks;
        return truth;
    };
    auto reject=[&](const std::string& s,const Skip& skip,Point q={},bool hash=false) {
        auto d=digest(s);
        if(hash) d[0]^=1;
        for(auto method:methods) {
            try {(void)method(s,d,q,skip);}
            catch(const std::domain_error&){continue;}
            catch(const std::invalid_argument&){continue;}
            throw std::runtime_error("malformed fixture accepted");
        }
        ++rejects;
    };
    Skip start;
    std::iota(start.begin(),start.end(),0u);
    for(auto n:{22u,23u,24u,25u,26u,35u,36u,37u,38u,53u,67u,87u,121u,259u,2050u,2069u,2070u,4217u}) {
        std::vector<Point> pts(n);
        for(bool broad:{false,true}) {
            for(auto& v:pts) v=randpoint(broad);
            verify(pts,start,randpoint(broad));
            verify(pts,start,pts.back());
            std::vector<u32> ids(n);
            std::iota(ids.begin(),ids.end(),0u);
            std::shuffle(ids.begin(),ids.end(),rng);
            Skip scatter;
            std::copy_n(ids.begin(),21,scatter.begin());
            std::sort(scatter.begin(),scatter.end());
            verify(pts,scatter,randpoint(broad));
            verify(pts,scatter,pts[scatter[3]]);
        }
    }
    const float tiny=std::bit_cast<float>(1u),large=std::numeric_limits<float>::max();
    for(u32 offset=0;offset<32;++offset) {
        std::vector<Point> pts(2129,{1,0x1p-30f,0});
        pts[3]={0,0,0}; // exact match must be excluded
        const u32 winner=21+offset;
        pts[winner]=pts[winner+2048]={1,0,0};
        require(verify(pts,start,{}).id==winner,"tiled tie or excluded ID");
        pts.assign(211,{large,large,0});pts[winner]={large,0,0};
        require(verify(pts,start,{}).id==winner,"overflow");
        pts.assign(211,{2*tiny,0,0});pts[winner]={-tiny,-0.f,0};
        require(verify(pts,start,{}).id==winner,"subnormal");
        pts.assign(211,{0,0,0});pts[winner]={1,0,0};
        require(verify(pts,start,{large,0,0}).id==winner,"difference lost in binary64");
    }
    std::vector<Point> pts(103,{0,0,0});
    auto good=encode(pts);
    reject(good,start,{},true);
    reject(good+"?",start);
    reject(good.substr(0,good.size()-1),start);
    auto invalid=good;
    invalid[invalid.find("float x")+6]='y';
    reject(invalid,start);
    invalid=good;
    invalid[invalid.find("little_endian")]='b';
    reject(invalid,start);
    for(u32 v:{0x7f800000u,0xff800000u,0x7fc00001u}) {
        const auto badval=std::bit_cast<float>(v);
        reject(good,start,{badval,0,0});
        for(u32 i=0;i<pts.size();++i) {
            pts[i]=i%3==0?Point{badval,0,0}:i%3==1?Point{0,badval,0}:Point{0,0,badval};
            reject(encode(pts),start);
            pts[i]={};
        }
    }
    auto badset=start;badset[5]=4;reject(good,badset);
    badset=start;badset[20]=103;reject(good,badset);
    if(std::fesetround(FE_DOWNWARD)!=0) bad();
    reject(good,start);
    if(std::fesetround(FE_TONEAREST)!=0) bad();
    const auto old=_mm_getcsr();
    for(unsigned mode:{1u<<15,1u<<6,1u<<13}) {_mm_setcsr(old|mode);reject(good,start);}
    _mm_setcsr(old);
    std::cout<<checks<<" valid and "<<rejects<<" rejection cases per method, "
        <<std::size(methods)<<" methods; independent oracle and SHA ok. No real data, no timing.\n";
}
} // namespace fixture
int main() try {fixture::check();}
catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
