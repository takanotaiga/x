#include "compact.hpp"
#include "raw_scan.hpp"
#include "raw_pairs.hpp"
#include "data.hpp"
#include <atomic>
#include <chrono>
#include <functional>
#include <iostream>
#include <iomanip>
#include <string>

using namespace xnn;
namespace {
using Clock=std::chrono::steady_clock;
auto stamp() {
    std::atomic_signal_fence(std::memory_order_seq_cst);
    auto t=Clock::now();
    std::atomic_signal_fence(std::memory_order_seq_cst);
    return t;
}
constexpr std::array<u32,8> stops={1,8,32,33,64,256,1024,16384};
constexpr u32 last=stops.back();
struct Sample {
    std::array<double,stops.size()> ns{};
    double setup=0;
    u64 bytes=0;
};
using Points=std::vector<Point>;
template<class Factory>
Sample run(Factory build,const Point* q,Hit* out,bool batch,u32 limit=last) {
    Sample s;
    const auto start=stamp();
    auto index=build();
    auto elapsed=[&]{return std::chrono::duration<double,std::nano>(stamp()-start).count();};
    s.setup=elapsed();
    u32 lo=0;
    for(u32 step=0;step<stops.size();++step) {
        const auto hi=stops[step];
        if(hi>limit) break;
        if constexpr(requires { index.nearest_many(q,1,out); }) {
            if(batch && hi-lo>1) index.nearest_many(q+lo,hi-lo,out+lo);
            else for(u32 j=lo;j<hi;++j) out[j]=index.nearest(q[j]);
        } else for(u32 j=lo;j<hi;++j) out[j]=index.nearest(q[j]);
        s.ns[step]=elapsed();
        lo=hi;
    }
    s.bytes=index.bytes();
    return s;
}
struct Method {
    std::string name;
    std::function<Sample(const Point*,Hit*)> execute;
    u32 limit=last;
};
template<int Type>
struct Direct {
    const Points& p;
    Hit nearest(Point q) const {
        if constexpr(Type==0) return stream::nearest(p,q);
        if constexpr(Type==1) return raw::scan<true,512>(p,q);
#if defined(__AVX2__) && !defined(__AVX512F__)
        if constexpr(Type==2) return raw::pairs<true>(p,q);
#endif
        return raw::scan<true,256>(p,q);
    }
    std::size_t bytes() const {return 0;}
};

void benchmark(u32 n,u32 repeats,u64 seed,std::string_view law) {
    stream::Data data(seed);
    const auto p=data.generate(n,law);
    std::vector<Method> methods;
    auto add=[&]<class Index>(std::string name,u32 value,bool batch) {
        methods.push_back({name,[&,value,batch](auto q,auto out) {
            return run([&]{return Index(p,value);},q,out,batch);
        }});
    };
    add.operator()<stream::Progressive>("online",32,false);
    add.operator()<stream::Progressive>("online-batch",32,true);
    add.operator()<stream::Compact>("compact",24,true);
    add.operator()<FacetGrid>("facet",8,false);
    methods.push_back({"flat",[&](auto q,auto out) {
        return run([&]{return FacetGrid(p,8,false,false);},q,out,false);
    }});
    for(u32 b:{32,64,128,256}) add.operator()<SimdKdTree>("kd"+std::to_string(b),b,true);
    auto direct=[&]<int Type>(std::string name) {
        methods.push_back({name,[&](auto q,auto out) {
            return run([&]{return Direct<Type>{p};},q,out,false,64);
        },64});
    };
    direct.operator()<0>("window");
    direct.operator()<1>("raw512");
    direct.operator()<3>("raw256");
#if defined(__AVX2__) && !defined(__AVX512F__)
    direct.operator()<2>("pairs");
#endif

    std::vector<Hit> hits(last),truth(last);
    std::mt19937_64 rng(seed+1147);
    std::vector<u64> evict(128ull*1024*1024/sizeof(u64),1);
    volatile u64* buffer=evict.data();
    for(u32 round=0;round<repeats;++round) {
        const auto queries=data.generate(last,law);
        {
            const SimdKdTree independent(p,16);
            for(u32 j=0;j<last;++j) truth[j]=independent.nearest(queries[j]);
            for(u32 j=0;j<last;++j) if(n<=256 || j<64 || j%1024==1023)
                if(brute_force(p,queries[j])!=truth[j]) throw std::runtime_error("reference failure");
        }
        std::shuffle(methods.begin(),methods.end(),rng);
        u32 slot=0;
        for(const auto& m:methods) {
            std::fill(hits.begin(),hits.end(),Hit{});
            for(std::size_t i=0;i<evict.size();i+=8) buffer[i]=buffer[i]+1;
            const auto s=m.execute(queries.data(),hits.data());
            if(!std::equal(hits.begin(),hits.begin()+m.limit,truth.begin()))
                throw std::runtime_error("answer mismatch: "+m.name);
            std::cout<<law<<','<<n<<','<<seed<<','<<round<<','<<slot++<<','<<isa()<<','
                     <<m.name<<','<<s.bytes<<','<<std::fixed<<std::setprecision(0)<<s.setup;
            for(u32 i=0;i<stops.size();++i) {
                std::cout<<',';
                if(stops[i]<=m.limit) std::cout<<s.ns[i];
            }
            std::cout<<','<<truth[0].d2<<','<<truth[0].id<<'\n';
        }
        std::cout.flush();
    }
}
} // namespace
int main(int argc,char** argv) try {
    if(argc!=4) throw std::invalid_argument("usage: progressive N repeats seed");
    auto number=[](const char* s,u32 limit) {
        auto x=std::stoull(s);
        if(!x || x>limit) throw std::invalid_argument("size out of range");
        return u32(x);
    };
    u32 n=number(argv[1],1u<<29),reps=number(argv[2],100000);
    auto seed=std::stoull(argv[3]);
    std::cout<<"law,n,seed,trial,slot,isa,method,bytes,setup_ns";
    for(u32 stop:stops) std::cout<<",q"<<stop<<"_ns";
    std::cout<<",d2,id\n";
    for(auto law:{"uniform","clustered","skew"}) benchmark(n,reps,seed,law);
} catch(const std::exception& e) {
    std::cerr<<"error: "<<e.what()<<"\n";
    return 1;
}
