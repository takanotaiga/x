// Frozen, single-thread, fully checked 16-query batch campaign.
// --order enumerates only the method names and slots; no fixture or timing.
#include "qmask_controls.hpp"
#include "qmask_cases.hpp"
#include "compact.hpp"
#include "box_tree.hpp"
#include "cross.hpp"
#include <atomic>
#include <ctime>
#include <fstream>
#include <functional>
#include <iostream>
#include <numeric>
#include <sched.h>
#include <string>
#if !defined(XNN_STREAM8) || !defined(__AVX512F__) || !defined(__AVX512VL__) || !defined(__AVX2__)
#error "QMask gate needs AVX-512F+VL, AVX2 and XNN_STREAM8"
#endif
namespace {
using namespace xnn;
using namespace xnn::micro;
using Batch=Answers<16>;
constexpr u32 count=42;
constexpr std::array<const char*,9> laws={"uniform","clustered","skew","uniform",
                                         "clustered","skew","off","ties","late"};
void require(bool ok,const char* reason) { if(!ok) throw std::runtime_error(reason); }
u64 stamp(clockid_t which) {
    std::atomic_signal_fence(std::memory_order_seq_cst);
    timespec t{};
    require(clock_gettime(which,&t)==0,"timer failure");
    std::atomic_signal_fence(std::memory_order_seq_cst);
    return u64(t.tv_sec)*1000000000ull+u64(t.tv_nsec);
}
struct Sample { Batch hits; u64 build,wall,cpu; };
inline Sample finish(const Batch& hits,u64 cpu,u64 wall,u64 build) {
    // Force all returned values to be available before stopping the timer.
    asm volatile("" : : "m"(hits) : "memory");
    const auto end=stamp(CLOCK_MONOTONIC_RAW);
    const auto used=stamp(CLOCK_THREAD_CPUTIME_ID)-cpu;
    return {hits,build,end-wall,used};
}
template<class F>
Sample plain(F fn) {
    const auto cpu=stamp(CLOCK_THREAD_CPUTIME_ID);
    const auto wall=stamp(CLOCK_MONOTONIC_RAW);
    const auto hits=fn();
    return finish(hits,cpu,wall,0);
}
template<class Factory>
Sample indexed(const Queries<16>& q,Factory make) {
    const auto cpu=stamp(CLOCK_THREAD_CPUTIME_ID);
    const auto wall=stamp(CLOCK_MONOTONIC_RAW);
    const auto index=make();
    const auto build=stamp(CLOCK_MONOTONIC_RAW)-wall;
    Batch hits{};
    if constexpr(requires {index.nearest_many(q.data(),q.size(),hits.data());}) {
        index.nearest_many(q.data(),q.size(),hits.data());
    } else for(u32 j=0;j<q.size();++j) hits[j]=index.nearest(q[j]);
    return finish(hits,cpu,wall,build); // before index destruction
}
struct Method {
    std::string family,name;
    std::function<Sample()> run;
};
std::vector<Method> declare(const Case& f) {
    std::vector<Method> ms;
    auto direct=[&](std::string family,std::string name,auto fn) {
        ms.push_back({family,name,[fn]{return plain(fn);}});
    };
    direct("candidate","bitmap",[&]{return qmask<true>(f.p,f.q);});
    direct("fused","plain-map",[&]{return qmask<false>(f.p,f.q);});
    direct("fused","partial",[&]{return control::scalar(f.p,f.q);});
    direct("fused","tile1",[&]{return control::tiled<1>(f.p,f.q);});
    direct("fused","tile4",[&]{return control::tiled<4>(f.p,f.q);});
    direct("fused","across",[&]{return control::across(f.p,f.q);});
    for(auto list:{cross::kernels2(),cross::kernels512()}) for(auto kernel:list) {
        direct("repeated",std::string(kernel.isa)+":"+kernel.name,[&,kernel]{
            Batch hits{};
            for(u32 j=0;j<16;++j) hits[j]=kernel.solve(f.p,f.q[j]);
            return hits;
        });
    }
    auto sweep=[&]<u32 Ahead,bool Min>(const char* name) {
        direct("repeated",std::string("AVX512F+VL:")+name,[&]{
            Batch hits{};
            for(u32 j=0;j<16;++j)
                hits[j]=stream::impl::window<false,4,Ahead,Min>(f.p,f.q[j],nullptr);
            return hits;
        });
    };
    sweep.operator()<512,false>("mask4-512");
    sweep.operator()<1024,false>("mask4-1024");
    sweep.operator()<256,true>("min4-256");
    sweep.operator()<512,true>("min4-512");
    sweep.operator()<1024,true>("min4-1024");
    for(u32 leaf:{8,16,32,64,128,256}) ms.push_back({"kd","kd"+std::to_string(leaf),
        [&,leaf]{return indexed(f.q,[&]{return SimdKdTree(f.p,leaf);});}});
    for(u32 leaf:{32,64,128}) ms.push_back({"nonkd","bvh"+std::to_string(leaf),
        [&,leaf]{return indexed(f.q,[&]{return stream::BoxTree(f.p,leaf);});}});
    ms.push_back({"nonkd","flat8",[&]{return indexed(f.q,[&]{return FacetGrid(f.p,8,false,false);});}});
    ms.push_back({"nonkd","facet8",[&]{return indexed(f.q,[&]{return FacetGrid(f.p,8);});}});
    ms.push_back({"nonkd","compact24",[&]{return indexed(f.q,[&]{return stream::Compact(f.p,24);});}});
    require(ms.size()==count,"method count");
    return ms;
}
std::array<u32,count> shuffle(std::mt19937_64& rng) {
    std::array<u32,count> order;
    std::iota(order.begin(),order.end(),0u);
    for(u32 i=count;i>1;--i) {
        const u64 below=(u64(0)-i)%i;
        u64 r;
        do {r=rng();} while(r<below);
        std::swap(order[i-1],order[r%i]);
    }
    return order;
}
u64 digest(const Batch& hits) {
    // FNV-1a, consecutive little-endian 32-bit IDs then 64-bit squared
    // distances. Equality always uses the entire tuple, never a hash.
    u64 x=14695981039346656037ull;
    auto emit=[&](u64 n,int bytes) {
        for(int b=0;b<bytes;++b) {x^=n&255; x*=1099511628211ull; n>>=8;}
    };
    for(auto h:hits) {emit(h.id,4); emit(u64(h.d2),8);}
    return x;
}
void output_header(std::ostream& out) {
    out<<"g,law,n,seed,trial,slot,family,method,build_ns,wall_ns,cpu_ns,okbits,hash,expected_hash";
    for(u32 j=0;j<16;++j) out<<",id"<<j<<",d2_"<<j;
    out<<'\n';
}
void run(bool order_only) {
    cpu_set_t set;
    CPU_ZERO(&set);
    require(sched_getaffinity(0,sizeof(set),&set)==0 && CPU_COUNT(&set)==1 && CPU_ISSET(0,&set),
            "CPU 0 required");
    std::mt19937_64 rng(4790587);
    std::vector<u64> memory;
    std::ofstream ref;
    if(!order_only) {
        memory.resize((128ull<<20)/sizeof(u64),1);
        ref.exceptions(std::ios::failbit|std::ios::badbit);
        ref.open("oracle.csv");
        ref<<"g,trial,seed,j,id,d2\n";
    }
    volatile auto* condition=memory.data();
    u32 checked=0;
    for(u32 g=0;g<laws.size();++g) {
        const auto law=laws[g];
        const u32 n=(g>=3 && g<=5)?1000003:262144;
        std::ofstream out;
        if(!order_only) {
            out.exceptions(std::ios::failbit|std::ios::badbit);
            out.open("g"+std::to_string(g)+".csv");
            output_header(out);
        }
        for(u32 t=0;t<5;++t) {
            const u64 seed=4712927+4099*g+257*t;
            const auto order=shuffle(rng);
            const auto f=order_only?Case{}:generate(n,law,seed);
            const auto methods=declare(f);
            if(order_only) {
                for(u32 s=0;s<count;++s) {
                    const auto& m=methods[order[s]];
                    std::cout<<g<<' '<<law<<' '<<n<<' '<<seed<<' '<<t<<' '<<s<<' '
                             <<m.family<<' '<<m.name<<'\n';
                }
                continue;
            }
            const auto gold=control::oracle(f.p,f.q);
            for(u32 j=0;j<16;++j) ref<<g<<','<<t<<','<<seed<<','<<j<<','<<gold[j].id<<','<<gold[j].d2<<'\n';
            ref.flush();
            for(u32 s=0;s<count;++s) {
                const auto& m=methods[order[s]];
                for(std::size_t i=0;i<memory.size();i+=8) condition[i]=condition[i]+1;
                const auto sample=m.run();
                u32 bits=0;
                for(u32 j=0;j<16;++j) if(sample.hits[j]==gold[j]) bits|=1u<<j;
                out<<g<<','<<law<<','<<n<<','<<seed<<','<<t<<','<<s<<','<<m.family<<','<<m.name
                   <<','<<sample.build<<','<<sample.wall<<','<<sample.cpu<<','<<bits
                   <<','<<digest(sample.hits)<<','<<digest(gold);
                for(auto h:sample.hits) out<<','<<h.id<<','<<h.d2;
                out<<'\n';
                out.flush();
                require(bits==65535,"ID/distance mismatch");
                require(sample.build<sample.wall && sample.cpu>0 &&
                        (sample.build>0)==(m.family=="kd" || m.family=="nonkd"),"timer check");
                ++checked;
            }
        }
        if(!order_only) out.close();
    }
    if(order_only) { std::cout.flush(); require(std::cout.good(),"order output"); }
    else { ref.close(); require(checked==1890,"incomplete campaign"); }
}
} // namespace
int main(int argc,char** argv) try {
    require(argc==2,"expected --order or --campaign");
    const std::string_view mode=argv[1];
    require(mode=="--order" || mode=="--campaign","unknown mode");
    run(mode=="--order");
} catch(const std::exception& e) { std::cerr<<e.what()<<'\n';return 1; }
