// One synthetic JointRing gate. No data files or query cache.
#include "organized.hpp"
#include "box_tree.hpp"
#include "cross.hpp"
#include "raw_scan.hpp"
#include <atomic>
#include <chrono>
#include <ctime>
#include <functional>
#include <iostream>
#include <numeric>
#include <random>
#include <sched.h>
#include <string>
#if !defined(__AVX512F__) || !defined(__AVX512VL__) || !defined(__AVX2__)
#error "This synthetic gate requires native AVX-512F+VL and AVX2"
#endif
namespace {
using namespace xnn;
using namespace xnn::organized;
using Data=std::vector<Point>;
void require(bool ok,const char* why) {if(!ok) throw std::runtime_error(why);}

// Independent unsigned-128 exhaustive arithmetic, no shared distance helper.
Hit reference(const Data& p,Point q) {
    using U=__uint128_t;
    auto sq=[](i32 x,i32 y) {
        const u64 d=x>y?u64(i64(x)-y):u64(i64(y)-x);
        return U(d)*d;
    };
    auto best=~U(0);
    u32 id=none;
    for(u32 i=0;i<p.size();++i) if(p[i].z) {
        auto a=p[i];
        const auto d=sq(a.x,q.x)+sq(a.y,q.y)+sq(a.z,q.z);
        if(d<best) {best=d;id=i;}
    }
    if(id==none) return {};
    require(best<=U(std::numeric_limits<i64>::max()),"overflow oracle");
    return {i64(best),id};
}
i32 rounded(i64 x,i64 f){return i32((x+(x>=0?f/2:-f/2))/f);}
Point project(i32 x,i32 y,i32 z,Camera c) {
    return {rounded(i64(x-c.cx)*z,c.f),rounded(i64(y-c.cy)*z,c.f),z};
}
struct Draw {
    std::mt19937_64 rng;
    explicit Draw(u64 s):rng(s) {}
    u32 next(u32 n){return u32((__uint128_t(rng())*n)>>64);}
    i32 depth(bool skew) {
        u64 v=next(65536);
        if(skew) {v=(v*v)>>16;v=(v*v)>>16;}
        return 4096+i32(v>>4);
    }
};

// Same AoS arithmetic as raw::scan on AVX-512. The dense trusted
// frame contract makes full validation and hole checks unnecessary.
// Still check query, shape and metadata within each direct call.
template<bool Ahead>
Hit known_full(const Data& pts,Point q,Camera c) {
    using namespace xnn::raw;
    c.check(pts.size());validate(q);
    constexpr u32 Distance=256;
    Hit h;
    const auto n=u32(pts.size());
    u32 i=0;
    // Subtract in the original interleaved order. Lanes 0,2,...,14 of
    // each permutation feed signed 32x32->64 products. Each of the two
    // groups of eight points needs only two source vectors.
    alignas(64) i32 shifts[3*width], order[6][width];
    for (u32 j=0;j<3*width;++j) shifts[j]=q.axis(j%3);
    for (u32 d=0;d<6;++d) for (u32 j=0;j<width;++j)
        order[d][j]=i32(3*(j/2)+d%3+8*(d/3));
    const auto a0=read(shifts),a1=read(shifts+width),a2=read(shifts+2*width);
    const auto ox=read(order[0]),oy=read(order[1]),oz=read(order[2]);
    const auto ox1=read(order[3]),oy1=read(order[4]),oz1=read(order[5]);
    auto norm=[](V x,V y,V z) {
        auto sq=[](V v) {return _mm512_maskz_mul_epi32(0xff,v,v);};
        return _mm512_add_epi64(_mm512_add_epi64(sq(x),sq(y)),sq(z));
    };
    for(;i+width<=n;i+=width) {
        if constexpr(Ahead) {
            if(i+Distance+width<=n) {
                const auto* next=reinterpret_cast<const std::byte*>(pts.data()+i+Distance);
                for(u32 k=0;k<width*sizeof(Point);k+=64) prefetch(next+k);
            }
        }
        const auto* data=reinterpret_cast<const unsigned char*>(pts.data()+i);
        auto a=read(data),b=read(data+sizeof(V)),c=read(data+2*sizeof(V));
        a=sub(a,a0);b=sub(b,a1);c=sub(c,a2);
        const auto d0=norm(_mm512_permutex2var_epi32(a,ox,b),
                           _mm512_permutex2var_epi32(a,oy,b),
                           _mm512_permutex2var_epi32(a,oz,b));
        const auto d1=norm(_mm512_permutex2var_epi32(b,ox1,c),
                           _mm512_permutex2var_epi32(b,oy1,c),
                           _mm512_permutex2var_epi32(b,oz1,c));
        // Evaluate every distance. A horizontal reduction is needed
        // only when a distance beats an earlier (hence lower-ID) site.
        const auto dm=_mm512_mask_min_epi64(d0,0xff,d0,d1);
        if (_mm512_cmplt_epi64_mask(dm,_mm512_set1_epi64(h.d2))) {
            const auto best=_mm512_reduce_min_epi64(dm);
            const auto target=_mm512_set1_epi64(best);
            const unsigned lo=_mm512_cmpeq_epi64_mask(d0,target);
            const unsigned hi=_mm512_cmpeq_epi64_mask(d1,target);
            h.id=i+std::countr_zero(lo|(hi<<8));
            h.d2=best;
        }
    }
    for(;i<n;++i) h.offer(squared(pts[i],q),i);
    return h;
}

using Clock=std::chrono::steady_clock;
auto stamp() {
    std::atomic_signal_fence(std::memory_order_seq_cst);
    const auto t=Clock::now();
    std::atomic_signal_fence(std::memory_order_seq_cst);
    return t;
}
u64 cpu_stamp() {
    timespec t{};
    if(clock_gettime(CLOCK_THREAD_CPUTIME_ID,&t)) throw std::runtime_error("thread clock");
    return u64(t.tv_sec)*1000000000+u64(t.tv_nsec);
}
u64 ns(Clock::time_point a,Clock::time_point b) {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(b-a).count();
}
struct Sample {
    Hit h;
    u64 build,total,cpu;
};
template<class Fn>
Sample run_direct(Fn fn) {
    const auto cpu=cpu_stamp();
    const auto a=stamp();
    const Hit h=fn();
    const auto b=stamp();
    return {h,0,ns(a,b),cpu_stamp()-cpu};
}
template<class Factory>
Sample run_index(Factory make,Point q) {
    const auto cpu=cpu_stamp();
    const auto a=stamp();
    const auto index=make();
    const auto b=stamp();
    const auto h=index.nearest(q);
    const auto d=stamp();
    const auto used=cpu_stamp()-cpu;
    return {h,ns(a,b),ns(a,d),used};
}
struct Method {
    std::string family,name;
    std::function<Sample(Point)> call;
};
std::vector<Method> make_methods(const Data& p,Camera c) {
    std::vector<Method> out;
    auto direct=[&](std::string kind,std::string name,auto fn) {
        out.push_back({kind,name,[fn](Point q) {
            return run_direct([&]{return fn(q);});
        }});
    };
    direct("structured","joint",[&,c](Point q){return nearest_trusted<Rule::joint>(p,q,c);});
    direct("structured","rings",[&,c](Point q){return nearest_trusted<Rule::rings>(p,q,c);});
    direct("structured","window",[&,c](Point q){return nearest_trusted<Rule::window>(p,q,c);});
    direct("structured","planes",[&,c](Point q){return nearest_trusted<Rule::planes>(p,q,c);});
    direct("structured","dual",[&,c](Point q){return nearest_trusted<Rule::dual>(p,q,c);});
    direct("trusted_full","raw",[&,c](Point q){return known_full<false>(p,q,c);});
    direct("trusted_full","raw-pf",[&,c](Point q){return known_full<true>(p,q,c);});
    direct("checked","joint",[&,c](Point q){return nearest_checked<Rule::joint>(p,q,c);});
    direct("checked","rings",[&,c](Point q){return nearest_checked<Rule::rings>(p,q,c);});
    direct("checked","raw-pf",[&,c](Point q){audit(p,c);return known_full<true>(p,q,c);});
    for(auto list:{cross::kernels2(),cross::kernels512()}) for(auto kernel:list)
        direct("raw",std::string(kernel.isa)+":"+kernel.name,[&,kernel](Point q){
            return kernel.solve(p,q);
        });
    for(u32 leaf:{8,16,32,64,128,256}) out.push_back({"kd","kd"+std::to_string(leaf),
        [&,leaf](Point q){return run_index([&]{return SimdKdTree(p,leaf);},q);}});
    for(u32 leaf:{32,64,128}) out.push_back({"nonkd","bvh"+std::to_string(leaf),
        [&,leaf](Point q){return run_index([&]{return stream::BoxTree(p,leaf);},q);}});
    out.push_back({"nonkd","flat8",[&](Point q){
        return run_index([&]{return FacetGrid(p,8,false,false);},q);}});
    out.push_back({"nonkd","facet8",[&](Point q){
        return run_index([&]{return FacetGrid(p,8);},q);}});
    require(out.size()==37,"wrong number of methods");
    return out;
}
u32 index_below(std::mt19937_64& rng,u32 k) {
    const auto limit=(u64(0)-k)%k;
    u64 r;
    do {r=rng();} while(r<limit);
    return u32(r%k);
}
void run() {
    cpu_set_t set;
    CPU_ZERO(&set);
    require(sched_getaffinity(0,sizeof(set),&set)==0 && CPU_COUNT(&set)==1 && CPU_ISSET(0,&set),
        "the fixed gate requires CPU 0 only");
    std::cout<<"depth query trial slot kind method build_ns total_ns cpu_ns d2 id expected_d2 expected_id ok\n";
    std::vector<u64> memory((128ull<<20)/sizeof(u64),1);
    volatile auto* condition=memory.data();
    std::mt19937_64 order_rng(2421479);
    constexpr i32 w=320,h=240;
    constexpr u32 n=w*h;
    const Camera c{w,h,7*w/8,w/2,h/2,7*w/16,4096,8192};
    const char* kinds[]={"inside","corner","front","behind"};
    u32 done=0;
    for(bool skew:{false,true}) {
        Draw gen(2178841+n+u64(skew));
        Data p;p.reserve(n);
        for(i32 y=0;y<h;++y) for(i32 x=0;x<w;++x)
            p.push_back(project(x,y,gen.depth(skew),c));
        audit(p,c); // independent fixture verification, not shared method state
        const auto methods=make_methods(p,c);
        for(u32 k=0;k<std::size(kinds);++k) {
            Draw query(2359421+n+u64(skew)+(u64(k+1)<<32));
            for(u32 t=0;t<7;++t) {
                i32 x=i32(query.next(w)),y=i32(query.next(h)),z=query.depth(skew);
                if(k==1) {
                    x=(t&1)?w+w/8:-w/8;
                    y=(t&2)?h+h/8:-h/8;
                }
                if(k==2) z=2048;
                if(k==3) z=-4096;
                const auto q=project(x,y,z,c);
                const auto expected=reference(p,q);
                std::array<u32,37> order;
                std::iota(order.begin(),order.end(),0u);
                for(u32 i=u32(order.size());i>1;--i)
                    std::swap(order[i-1],order[index_below(order_rng,i)]);
                for(u32 slot=0;slot<order.size();++slot) {
                    const auto& m=methods[order[slot]];
                    for(std::size_t j=0;j<memory.size();j+=8) condition[j]=condition[j]+1;
                    const auto sample=m.call(q);
                    const bool ok=sample.h==expected;
                    std::cout<<(skew?"quartic":"uniform")<<' '<<kinds[k]<<' '
                             <<t<<' '<<slot<<' '<<m.family<<' '<<m.name<<' '
                             <<sample.build<<' '<<sample.total<<' '<<sample.cpu<<' '
                             <<sample.h.d2<<' '<<sample.h.id<<' '<<expected.d2<<' '
                             <<expected.id<<' '<<ok<<'\n';
                    require(ok,"oracle mismatch");
                    ++done;
                }
                std::cout.flush();
            }
        }
    }
    require(done==2072 && std::cout.good(),"incomplete output");
}
} // namespace
int main(int argc,char**) try {
    require(argc==1,"synthetic only; no filenames allowed");
    run();
} catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
