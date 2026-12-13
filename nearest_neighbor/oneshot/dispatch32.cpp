// Diagnostic only. No production API changes, indexes, sampling outside
// the initial prefix, or measured-object inputs. AVX2 / AVX-512.
#include "trusted32_controls.hpp"
#include "binary32_oracle.hpp"
#include <atomic>
#include <chrono>
#include <ctime>
#include <iostream>
#include <numeric>
#include <random>
#include <string_view>
#include <vector>
#if !defined(__AVX2__)
#error "This synthetic smoke requires AVX2 or AVX-512"
#endif
namespace {
using namespace xnn::binary32;
using trusted::Counts;
namespace queue=trusted::impl;
namespace direct=trusted::controls;

constexpr u32 prefix=256, rows=65537, trials=7;
constexpr u64 seeds[]={1023719,1130743,1280959};
constexpr const char* laws[]={"surface","interior","exterior"};
struct Work: Counts {
    u32 busy=0; // estimated third-coordinate block admissions
    u32 prefix_slots=0;
    bool dense=false;
};
template<bool Track>
Hit dispatch(View p,Point q,Work* stats) {
    const u32 n=detail::input(p,q);
    if(n<prefix || !detail::filtered_environment())
        return direct::simd<Track,2048>(p,q,stats);
    detail::Best<Track> best(p,q,stats);
    for(u32 i=0;i<64;++i) best.visit(i);
    const std::array<const float*,3> col={p.x.data(),p.y.data(),p.z.data()};
    const std::array<double,3> center={best.center.x,best.center.y,best.center.z};
    const auto o=queue::choose(col,center,queue::radius(best.hi));
    for(u32 i=64;i<prefix;++i) best.visit(i);
    const auto r=queue::radius(best.hi);
    const queue::Window a(center[o.a],r),b(center[o.b],r);
    u32 hits=0;
    static_assert(16%queue::width==0);
    for(u32 i=0;i<prefix;i+=16) {
        u32 mask=0;
        for(u32 j=i;j<i+16;j+=queue::width)
            mask|=a.mask(col[o.a]+j)&b.mask(col[o.b]+j);
        hits+=(mask!=0);
    }
    if constexpr(Track) {
        stats->busy=hits;
        stats->dense=hits>=8;
        // 256 XYZ, 64 XYZ again for axis choice, and two 256-site masks.
        // Extra logical prefix reads only; not counting hardware traffic.
        stats->prefix_slots=3*prefix+3*64+2*prefix;
    }
    // Replay the ENTIRE input using an unchanged trusted kernel. The pilot
    // affects selection only, never the answer or a mathematical bound.
    if(hits>=8) return direct::simd<Track,2048>(p,q,stats);
    return queue::scan<Track>(p,q,stats);
}
struct Method {
    const char* name;
    Hit (*call)(View,Point,Work*);
};
template<auto Fast,auto Tracked> Hit invoke(View p,Point q,Work* w) {
    return w?Tracked(p,q,w):Fast(p,q,nullptr);
}
constexpr Method methods[]={
    {"dispatch",invoke<dispatch<false>,dispatch<true>>},
    {"rivet",invoke<queue::scan<false>,queue::scan<true>>},
    {"full",invoke<direct::branch<false,false>,direct::branch<true,false>>},
    {"partial",invoke<direct::branch<false,true>,direct::branch<true,true>>},
    {"simd",invoke<direct::simd<false,0>,direct::simd<true,0>>},
    {"simd512",invoke<direct::simd<false,512>,direct::simd<true,512>>},
    {"simd2048",invoke<direct::simd<false,2048>,direct::simd<true,2048>>},
    {"cube",invoke<direct::cube<false,0>,direct::cube<true,0>>},
    {"cube512",invoke<direct::cube<false,512>,direct::cube<true,512>>},
    {"cube2048",invoke<direct::cube<false,2048>,direct::cube<true,2048>>},
    {"slab",invoke<queue::scan<false,false,1,0,true>,queue::scan<true,false,1,0,true>>},
    {"slab2048",invoke<queue::scan<false,false,1,2048,true>,queue::scan<true,false,1,2048,true>>},
    {"two",invoke<queue::scan<false,false,1>,queue::scan<true,false,1>>},
    {"adaptive",invoke<queue::scan<false,true,1>,queue::scan<true,true,1>>},
    {"fixed",invoke<queue::scan<false,false>,queue::scan<true,false>>},
    {"branched",invoke<queue::scan<false,true,128,2048,false,false>,queue::scan<true,true,128,2048,false,false>>},
};
constexpr u32 total=std::size(methods);
struct Source {
    std::mt19937_64 rng;
    explicit Source(u64 seed):rng(seed) {}
    double unit() {return (double(rng()>>40)+.5)*0x1p-24;}
    Point draw(u32 family) {
        for(u32 i=0;i<4096;++i) {
            const double a=unit()*2-1,b=unit()*2-1,c=unit()*2-1;
            const double r2=(a*a+b*b)+c*c;
            if(r2>1 || r2==0) continue;
            // Uniform surface by normalized uniform ball, interior uniform
            // in volume to radius 0.9, exterior radial uniform in [1.1,2].
            const double s=family==1?.9:(family==0?1.:1.1+.9*unit())/std::sqrt(r2);
            return {float(a*s),float(b*s),float(c*s)};
        }
        throw std::runtime_error("sampling limit");
    }
};
struct Record {
    u64 estimates=0,second=0,third=0,overlap=0,exact=0,prefix=0,busy=0,dense=0;
    std::array<u64,trials> wall{},cpu{};
};
using Clock=std::chrono::steady_clock;
auto stamp(){
    std::atomic_signal_fence(std::memory_order_seq_cst);
    const auto t=Clock::now();
    std::atomic_signal_fence(std::memory_order_seq_cst);
    return t;
}
u64 median(std::array<u64,trials> a) {std::sort(a.begin(),a.end());return a[trials/2];}
void bench(bool timed,u64 seed) {
    Source sites(seed);
    std::vector<float> x(rows),y(rows),z(rows);
    for(u32 i=0;i<rows;++i) {
        auto a=sites.draw(0);x[i]=a.x;y[i]=a.y;z[i]=a.z;
    }
    const View points{x,y,z};
    std::vector<u64> scrub(timed?(128ull<<20)/sizeof(u64):0,1);
    volatile auto* mem=scrub.data();
    std::mt19937_64 rng(seed+937);
    for(u32 f=0;f<3;++f) {
        Source qs(seed+(u64(f+1)<<32));
        std::array<Record,total> rec{};
        for(u32 t=0;t<trials;++t) {
            const auto q=qs.draw(f);
            std::array<Hit,total> hits{};
            if(timed) {
                std::array<u32,total> order{};
                std::iota(order.begin(),order.end(),0u);
                std::shuffle(order.begin(),order.end(),rng);
                for(auto k:order) {
                    for(std::size_t i=0;i<scrub.size();i+=8) mem[i]=mem[i]+1;
                    auto c=std::clock();
                    auto start=stamp();
                    auto h=methods[k].call(points,q,nullptr);
                    auto stop=stamp();
                    rec[k].cpu[t]=u64((std::clock()-c)*1e9/CLOCKS_PER_SEC);
                    rec[k].wall[t]=std::chrono::duration_cast<std::chrono::nanoseconds>(stop-start).count();
                    hits[k]=h;
                }
            }
            const auto truth=oracle::brute(points,q);
            if(truth.id==none || truth.d2==Distance{}) throw std::runtime_error("self match");
            for(u32 k=0;k<total;++k) {
                Work w;
                if((timed && hits[k]!=truth) || methods[k].call(points,q,&w)!=truth ||
                   w.third>w.second || w.second>rows || w.estimates>w.third+(k==0?prefix:0))
                    throw std::runtime_error("result or logical count mismatch");
                auto& r=rec[k];
                r.estimates+=w.estimates;r.second+=w.second;r.third+=w.third;
                r.overlap+=w.ambiguous;r.exact+=w.dyadics;r.prefix+=w.prefix_slots;
                r.busy+=w.busy;r.dense+=w.dense;
            }
        }
        for(u32 k=0;k<total;++k) {
            const auto& r=rec[k];
            u32 wins=0;
            for(u32 t=0;t<trials;++t) {
                bool win=true;
                for(u32 j=0;j<total;++j) if(j!=k) win&=r.wall[t]<rec[j].wall[t];
                wins+=win;
            }
            std::cout<<seed<<' '<<laws[f]<<' '<<methods[k].name<<' '<<r.estimates<<' '
                     <<r.second<<' '<<r.third<<' '<<r.overlap<<' '<<r.exact<<' '
                     <<r.prefix<<' '<<r.busy<<' '<<r.dense;
            if(timed) std::cout<<' '<<median(r.wall)<<' '<<median(r.cpu)<<' '<<wins;
            std::cout<<'\n';
        }
    }
}
} // namespace
int main(int argc,char** argv) try {
    if(!detail::filtered_environment()) throw std::runtime_error("default FP environment required");
    const bool timed=argc==2 && std::string_view(argv[1])=="--smoke";
    if(!timed && !(argc==2 && std::string_view(argv[1])=="--work"))
        throw std::invalid_argument("expected --work or --smoke");
    std::cout<<"seed law name estimates second third ambiguous exact prefix_slots busy dense";
    if(timed) std::cout<<" wall_ns cpu_ns wins";
    std::cout<<'\n';
    if(timed) bench(true,seeds[0]); else for(auto s:seeds) bench(false,s);
} catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}

