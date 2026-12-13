// Guard: frozen, single-thread, fully checked 16-query batch campaign.
// --preflight audits fixture boundaries, slots and work only. No timing.
#include "qmask_controls.hpp"
#include "qmask_guard_cases.hpp"
#include "qmask_guard.hpp"
#include <sstream>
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
constexpr u32 count=44;
using guard_proposal::laws;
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
    direct("standalone","dense-safe",[&]{return guard::dense_safe(f.p,f.q);});
    direct("guard","failover",[&]{return guard::failover(f.p,f.q);});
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
// Independent domain audit. This code never calls a search and supplies
// no coordinates, bounds, or workspace to the measured methods.
std::string scan_fixture(const Case& f,u32 g,u32 t) {
    require(f.p.size()==guard_proposal::length(g) && f.q.size()==16,"fixture dimensions");
    const std::string_view law=guard_proposal::laws[g];
    const bool sheet=law=="slabPatch";
    i64 lo[2][3],hi[2][3];
    u64 hash=14695981039346656037ull;
    for(int k=0;k<2;++k) for(int d=0;d<3;++d) {
        lo[k][d]=(1ll<<29);
        hi[k][d]=-(1ll<<29)-1;
    }
    auto admit=[&](Point p,u32 i,int query) {
        const i64 xyz[]={p.x,p.y,p.z};
        for(int d=0;d<3;++d) {
            const i64 v=xyz[d];
            require(v>=-536870912 && v<=536870911,"out of range");
            lo[query][d]=std::min(lo[query][d],v);
            hi[query][d]=std::max(hi[query][d],v);
            hash=(hash^u32(v))*1099511628211ull;
        }
        if(sheet) {
            const i64 elevation=0;
            const auto dz=xyz[2]-elevation-(xyz[0]+xyz[1])/4;
            require(dz>=-524288 && dz<=524287,"sheet thickness");
        } else if(law=="burst" || law=="denseEnd") {
            if(query || (law=="burst"?(i>=8192 && i<8272):i>=65536))
                require(p==Point{},"burst/denseEnd origin");
        } else if(law=="ties") {
            const i64 norm=xyz[0]*xyz[0]+xyz[1]*xyz[1]+xyz[2]*xyz[2];
            require(norm==(query?0:(1ll<<56)),"tie radius");
        } else if(law=="late") {
            for(auto v:xyz) {
                if(!query && i<65536) require(v==536870911,"bad prefix");
                else require(v>=-33554432 && v<33554432,"late suffix");
            }
        }
    };
    u64 prefix=0;
    for(u32 i=0;i<f.p.size();++i) { admit(f.p[i],i,0); if(i==1) prefix=hash; }
    for(u32 j=0;j<f.q.size();++j) admit(f.q[j],j,1);
    if(sheet) for(int d=0;d<2;++d)
        require(hi[1][d]-lo[1][d]<=16777215,"query patch width");
    std::ostringstream row;
    row<<g<<','<<t<<','<<guard_proposal::seed(g,t)<<','<<law<<','<<f.p.size()<<','<<f.q.size()<<','<<hash;
    for(int k=0;k<2;++k) for(int d=0;d<3;++d) row<<','<<lo[k][d]<<','<<hi[k][d];
    row<<','<<prefix;
    return row.str();
}
// Separate untimed process only. No trace or answer is read by a solver.
void work_check(std::ostream& out,const Case& f,u32 g,u32 t) {
    guard::Trace tr,clean;
    Work original;
    const auto gold=control::oracle(f.p,f.q);
    require(guard::failover(f.p,f.q,&tr)==gold && guard::dense_safe(f.p,f.q,&clean)==gold &&
            qmask(f.p,f.q,&original)==gold,"preflight mismatch");
    require(tr.admitted==f.p.size() && tr.seed+tr.screened+tr.grouped+tr.tail==f.p.size() &&
            tr.pairs<=tr.screened+2048 && tr.max_debt<=1280 &&
            tr.scalar_exact()<=clean.scalar_exact()+8192+tr.screened+2048 &&
            tr.vector_exact()<=clean.vector_exact(),"preflight work bound");
    if(tr.transfer!=none) {
        require(tr.trigger!=none && tr.transfer>=tr.trigger && tr.transfer-tr.trigger<=48 &&
                tr.transfer%64==32 && tr.transfer==tr.seed+tr.screened,"transfer");
        require(control::oracle(Sites(f.p).first(tr.transfer),f.q)==tr.prefix,"prefix mismatch");
    }
    out<<g<<','<<t<<','<<f.p.size()<<','<<tr.admitted<<','<<tr.screened<<','<<tr.pairs<<','
       <<tr.max_debt<<','<<(tr.trigger==none?-1:i64(tr.trigger))<<','
       <<(tr.transfer==none?-1:i64(tr.transfer))<<','<<tr.grouped<<','<<tr.tail<<','
       <<tr.scalar_exact()<<','<<tr.vector_exact()<<','<<clean.scalar_exact()<<','
       <<clean.vector_exact()<<','<<original.exact<<','<<digest(gold)<<'\n';
}
void run(bool order_only) {
    cpu_set_t set;
    CPU_ZERO(&set);
    require(sched_getaffinity(0,sizeof(set),&set)==0 && CPU_COUNT(&set)==1 && CPU_ISSET(0,&set),
            "CPU 0 required");
    std::mt19937_64 rng(34912037);
    std::fstream bounds;
    bounds.exceptions(std::ios::failbit|std::ios::badbit);
    bounds.open("bounds.csv",order_only?std::ios::out:std::ios::in);
    const std::string heading="g,t,seed,law,n,q,hash,x0,x1,y0,y1,z0,z1,qx0,qx1,qy0,qy1,qz0,qz1,prefix";
    auto verify=[&](const std::string& row) {
        if(order_only) bounds<<row<<'\n';
        else {
            std::string line;
            std::getline(bounds,line);
            require(line==row,"fixture changed after preflight");
        }
    };
    verify(heading);
    std::vector<u64> memory;
    std::ofstream ref,work;
    if(order_only) {
        work.exceptions(std::ios::failbit|std::ios::badbit);
        work.open("work.csv");
        work<<"g,t,n,admitted,screened,pairs,max_debt,trigger,transfer,grouped,tail,"
              "guard_scalar,guard_vector,clean_scalar,clean_vector,qmask_exact,hash\n";
    } else {
        memory.resize((128ull<<20)/sizeof(u64),1);
        ref.exceptions(std::ios::failbit|std::ios::badbit);
        ref.open("oracle.csv");
        ref<<"g,trial,seed,j,id,d2\n";
    }
    volatile auto* condition=memory.data();
    u32 checked=0;
    for(u32 g=0;g<laws.size();++g) {
        const auto law=laws[g];
        const u32 n=guard_proposal::length(g);
        std::ofstream out;
        if(!order_only) {
            out.exceptions(std::ios::failbit|std::ios::badbit);
            out.open("g"+std::to_string(g)+".csv");
            output_header(out);
        }
        for(u32 t=0;t<7;++t) {
            const u64 seed=guard_proposal::seed(g,t);
            const auto order=shuffle(rng);
            const auto f=guard_proposal::fixture(g,t);
            verify(scan_fixture(f,g,t));
            const auto methods=declare(f);
            if(order_only) {
                work_check(work,f,g,t);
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
    bounds.close();
    if(order_only) { work.close(); std::cout.flush(); require(std::cout.good(),"order output"); }
    else { ref.close(); require(checked==3696,"incomplete campaign"); }
}
} // namespace
int main(int argc,char** argv) try {
    require(argc==2,"expected --preflight or --campaign");
    const std::string_view mode=argv[1];
    require(mode=="--preflight" || mode=="--campaign","unknown mode");
    run(mode=="--preflight");
} catch(const std::exception& e) { std::cerr<<e.what()<<'\n';return 1; }
