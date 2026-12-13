#define XNN_RAW_TYPES_ONLY
#include "cross.hpp"
#include "data.hpp"
#include <atomic>
#include <chrono>
#include <ctime>
#include <iostream>
#include <iomanip>
#include <string>
using namespace xnn;
namespace {
using Clock=std::chrono::steady_clock;
using Time=Clock::time_point;
Time stamp() {
    std::atomic_signal_fence(std::memory_order_seq_cst);
    auto t=Clock::now();
    std::atomic_signal_fence(std::memory_order_seq_cst);
    return t;
}
double ns(Time a,Time b) {return std::chrono::duration<double,std::nano>(b-a).count();}
std::vector<cross::Kernel> methods() {
    std::vector<cross::Kernel> m;
    for(auto span:{cross::kernels2(),cross::kernels512()})
        m.insert(m.end(),span.begin(),span.end());
    return m;
}
void check() {
    auto all=methods();
    u64 queries=0;
    auto verify=[&](const std::vector<Point>& p,Point q) {
        const auto truth=brute_force(p,q);
        for(const auto& m:all) if(m.solve(p,q)!=truth)
            throw std::runtime_error(std::string("cross-ISA mismatch: ")+m.isa+" "+m.name);
        ++queries;
    };
    const std::vector<Point> edge={{lower,lower,lower},{upper,upper,upper},
        {lower,upper,lower},{upper,lower,upper},{0,0,0},{1,0,0},{-1,0,0}};
    for(auto q:edge) {verify({},q); verify(edge,q);}
    stream::Data data(15871);
    for(auto law:{"uniform","clustered","skew","skew30","plane","line","needle","broad"}) {
        for(u32 n:{1,7,8,9,15,16,17,31,32,33,47,48,49,63,64,65,95,96,97,
                  127,128,129,191,192,193,255,256,257,1027,4093}) {
            auto p=data.generate(n,law);
            for(auto q:data.generate(29,law)) verify(p,q);
            for(auto q:edge) verify(p,q);
            verify(p,p.back());
        }
    }
    for(u32 k=0;k<257;++k) {
        std::vector<Point> p(257,{15,8,-5});
        p[k]={1,-1,0};
        verify(p,{0,0,0});
        p[(k+17)%p.size()]={0,1,1};
        verify(p,{0,0,0});
        for(auto invalid:{Point{lower-1,0,0},Point{0,upper+1,0},
                          Point{0,0,INT32_MIN},Point{INT32_MAX,0,0}}) {
            p[k]=invalid;
            for(const auto& m:all) {
                try { (void)m.solve(p,{15,8,-5}); } catch(const std::out_of_range&) { continue; }
                throw std::runtime_error("accepted invalid site");
            }
        }
    }
#ifdef XNN_STREAM8
    // A later physical stream may be visited before a lower-ID tie.
    for (unsigned n:{511,512,513,543,544,545,1055,1056,1057,8243}) {
        std::vector<Point> p(n,{10,10,10});
        for(unsigned k=0;k<128;++k) {
            p[96+k]={-1,0,0};
            p[n-160+k]={1,0,0};
            verify(p,{0,0,0});
            p[96+k]=p[n-160+k]={10,10,10};
        }
        for(unsigned k=0;k<n;k+=31) {
            p[k]={0,0,INT32_MIN};
            for(const auto& m:all) {
                try { (void)m.solve(p,{10,10,10}); } catch(const std::out_of_range&) {continue;}
                throw std::runtime_error("bad interleaved validation");
            }
            p[k]={10,10,10};
        }
    }
#endif
    for(const auto& m:all) {
        try { (void)m.solve({},Point{upper+1,0,0}); } catch(const std::out_of_range&) { continue; }
        throw std::runtime_error("accepted invalid query");
    }
    std::cout<<"ok: "<<queries<<" queries against exhaustive oracle, "<<all.size()
             <<" same-process kernels, validation and tie tests\n";
}
void bench(u32 n,u32 rounds,u64 seed,std::string_view law) {
    stream::Data data(seed);
    const auto p=data.generate(n,law);
    constexpr u32 warm=16;
    const auto q=data.generate(u64(rounds)*(1+warm),law);
    std::vector<Hit> oracle;
    for(Point a:q) oracle.push_back(brute_force(p,a));
    std::vector<u64> evict(128ull*1024*1024/sizeof(u64),1);
    volatile u64* sweep=evict.data();
    std::array<Hit,warm> hits;
    std::mt19937_64 rng(seed+7);
    auto order=methods();
    for(u32 round=0;round<rounds;++round) {
        const u64 start=u64(round)*(1+warm);
        std::shuffle(order.begin(),order.end(),rng);
        u32 slot=0;
        for(const auto& m:order) {
            for(std::size_t k=0;k<evict.size();k+=8) sweep[k]=sweep[k]+1;
            const auto cpu=std::clock();
            const auto t0=stamp();
            const auto result=m.solve(p,q[start]);
            const auto t1=stamp();
            const auto cpu_ns=1e9*(std::clock()-cpu)/CLOCKS_PER_SEC;
            const auto wc=std::clock();
            const auto a=stamp();
            for(u32 i=0;i<warm;++i) hits[i]=m.solve(p,q[start+1+i]);
            const auto b=stamp();
            const auto warm_cpu=1e9*(std::clock()-wc)/CLOCKS_PER_SEC/warm;
            if(result!=oracle[start] || !std::equal(hits.begin(),hits.end(),oracle.begin()+start+1))
                throw std::runtime_error(std::string("oracle mismatch: ")+m.name);
            std::cout<<law<<','<<n<<','<<seed<<','<<round<<','<<slot++<<','<<m.isa<<','<<m.name<<','
                     <<std::fixed<<std::setprecision(2)<<ns(t0,t1)<<','<<cpu_ns<<','
                     <<ns(a,b)/warm<<','<<warm_cpu<<','<<warm<<','
                     <<result.d2<<','<<result.id<<'\n';
        }
        std::cout.flush();
    }
}
} // namespace

int main(int argc,char** argv) try {
    if(argc==1) {check();return 0;}
    if(argc!=4) throw std::invalid_argument("usage: cross [N rounds seed]");
    auto val=[](const char* s,u64 cap) {
        const auto x=std::stoull(s);
        if(x==0||x>cap) throw std::invalid_argument("invalid size");
        return u32(x);
    };
    u32 n=val(argv[1],1u<<29),rounds=val(argv[2],100000);
    const auto seed=std::stoull(argv[3]);
    std::cout<<"distribution,n,seed,trial,slot,isa,method,total_ns,cpu_ns,"
                "warm_ns,warm_cpu_ns,warm_queries,d2,id\n";
    for(auto d:{"uniform","clustered","skew"}) bench(n,rounds,seed,d);
} catch(const std::exception& e) {
    std::cerr<<"error: "<<e.what()<<'\n';
    return 1;
}
