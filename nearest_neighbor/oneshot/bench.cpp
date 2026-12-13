#include "one_shot.hpp"
#include "raw_scan.hpp"
#include "raw_pairs.hpp"
#include "box_tree.hpp"
#include "data.hpp"
#include <atomic>
#include <chrono>
#include <ctime>
#include <functional>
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
struct Sample {
    double build=0,total=0,cpu=0,warm=0,warm_cpu=0;
    u64 bytes=0,read=0,full=0,nodes=0,cells=0;
    Hit result;
};
struct Input {
    Point first;
    const Point* later;
    Hit* out;
    u32 count;
};
template<class Factory>
Sample indexed(Factory make,Input block) {
    Sample v;
    const auto cpu=std::clock();
    const auto t0=stamp();
    const auto index=make();
    const auto t1=stamp();
    v.result=index.nearest(block.first);
    const auto t2=stamp();
    v.cpu=1e9*(std::clock()-cpu)/CLOCKS_PER_SEC;
    v.build=ns(t0,t1);
    v.total=ns(t0,t2);
    const auto wc=std::clock();
    const auto a=stamp();
    if constexpr(requires { index.nearest_many(block.later,block.count,block.out); })
        index.nearest_many(block.later,block.count,block.out);
    else for(u32 j=0;j<block.count;++j) block.out[j]=index.nearest(block.later[j]);
    const auto b=stamp();
    v.warm_cpu=1e9*(std::clock()-wc)/CLOCKS_PER_SEC/block.count;
    v.warm=ns(a,b)/block.count;
    v.bytes=index.bytes();
    Count count;
    if(index.nearest(block.first,&count)!=v.result) throw std::runtime_error("counter mismatch");
    v.nodes=count.nodes;
    v.cells=count.cells;
    v.full=count.points;
    v.read=count.lanes;
    return v;
}
template<bool Track>
Hit partial(const std::vector<Point>& p,Point q,stream::Stats* s=nullptr) {
    stream::impl::input(p,q);
    Hit h;
    for(u32 i=0;i<p.size();++i) {
        const auto a=p[i];
        validate(a);
        auto d=square(i64(a.x)-q.x);
        if(d>h.d2) continue;
        d+=square(i64(a.y)-q.y);
        if(d>h.d2) continue;
        if constexpr(Track) ++s->exact;
        h.offer(d+square(i64(a.z)-q.z),i);
    }
    return h;
}
enum class Direct {Window,Raw,Prefetch,Partial,Pairs,PairsPF};
template<Direct mode,u32 G=4,u32 Ahead=256,bool MinFold=false>
Sample direct(const std::vector<Point>& p,Input block) {
    auto solve=[&](Point q) {
        if constexpr(mode==Direct::Window) return stream::impl::window<false,G,Ahead,MinFold>(p,q,nullptr);
        if constexpr(mode==Direct::Raw) return raw::full(p,q);
        if constexpr(mode==Direct::Prefetch) return raw::scan<true,Ahead>(p,q);
#if defined(__AVX2__) && !defined(__AVX512F__)
        if constexpr(mode==Direct::Pairs) return raw::pairs<false>(p,q);
        if constexpr(mode==Direct::PairsPF) return raw::pairs<true>(p,q);
#endif
        return partial<false>(p,q);
    };
    Sample v;
    const auto cpu=std::clock();
    const auto t0=stamp();
    v.result=solve(block.first);
    const auto t1=stamp();
    v.cpu=1e9*(std::clock()-cpu)/CLOCKS_PER_SEC;
    v.total=ns(t0,t1);
    const auto wc=std::clock();
    const auto a=stamp();
    for(u32 i=0;i<block.count;++i) block.out[i]=solve(block.later[i]);
    const auto b=stamp();
    v.warm_cpu=1e9*(std::clock()-wc)/CLOCKS_PER_SEC/block.count;
    v.warm=ns(a,b)/block.count;
    v.read=p.size();
    if constexpr(mode!=Direct::Window&&mode!=Direct::Partial) v.full=p.size();
    else {
        stream::Stats stats;
        const auto hit=mode==Direct::Window?stream::impl::window<true,G,Ahead,MinFold>(p,block.first,&stats):
                                          partial<true>(p,block.first,&stats);
        if(hit!=v.result) throw std::runtime_error("counter mismatch");
        v.full=stats.exact;
    }
    return v;
}
struct Method {std::string name; std::function<Sample(Input)> execute;};

void bench(u32 n,u32 rounds,u64 seed,std::string_view law,bool raw_only) {
    stream::Data data(seed);
    const auto p=data.generate(n,law=="off"?"clustered":law);
    constexpr u32 warm=16;
    const auto q=data.generate(u64(rounds)*(1+warm),law=="off"?"uniform":law);
    std::vector<Hit> oracle;
    for(Point a:q) oracle.push_back(brute_force(p,a));
    std::vector<Method> methods;
    methods.push_back({"window",[&](Input b){return direct<Direct::Window>(p,b);}});
    methods.push_back({"raw",[&](Input b){return direct<Direct::Raw>(p,b);}});
    methods.push_back({"raw-pf",[&](Input b){return direct<Direct::Prefetch>(p,b);}});
    methods.push_back({"partial",[&](Input b){return direct<Direct::Partial>(p,b);}});
#if defined(__AVX2__) && !defined(__AVX512F__)
    methods.push_back({"pairs",[&](Input b){return direct<Direct::Pairs>(p,b);}});
    methods.push_back({"pairs-pf",[&](Input b){return direct<Direct::PairsPF>(p,b);}});
#endif
#if defined(XNN_SCAN_SWEEP) && defined(__AVX512F__)
    if(!raw_only) throw std::invalid_argument("scan sweep requires: N rounds seed all raw");
    // Experimental schedules. Fixed candidates, no per-query winner selection.
    methods.push_back({"raw512",[&](Input b){return direct<Direct::Prefetch,4,512>(p,b);}});
    methods.push_back({"raw1024",[&](Input b){return direct<Direct::Prefetch,4,1024>(p,b);}});
    auto schedule=[&]<u32 G,u32 A,bool M>() {
        auto name=std::string(M?"min":"mask")+std::to_string(G)+"-"+std::to_string(A);
        methods.push_back({name,[&](Input b){return direct<Direct::Window,G,A,M>(p,b);}});
    };
    schedule.operator()<3,512,false>();
    schedule.operator()<4,512,false>();
    schedule.operator()<4,1024,false>();
    schedule.operator()<3,512,true>();
    schedule.operator()<4,256,true>();
    schedule.operator()<4,512,true>();
    schedule.operator()<4,1024,true>();
#endif
    if(!raw_only) {
        for(u32 leaf:{8,16,32,64,128,256})
            methods.push_back({"kd"+std::to_string(leaf),[&,leaf](Input b){
                return indexed([&]{return SimdKdTree(p,leaf);},b);
            }});
        for(u32 leaf:{32,64,128})
            methods.push_back({"bvh"+std::to_string(leaf),[&,leaf](Input b){
                return indexed([&]{return stream::BoxTree(p,leaf);},b);
            }});
        methods.push_back({"flat8",[&](Input b){
            return indexed([&]{return FacetGrid(p,8,false,false);},b);
        }});
        methods.push_back({"facet8",[&](Input b){
            return indexed([&]{return FacetGrid(p,8);},b);
        }});
    }
    std::vector<u64> evict(128ull*1024*1024/sizeof(u64),1);
    volatile u64* sweep=evict.data();
    std::array<Hit,warm> hits;
    std::mt19937_64 rng(seed+7);
    for(u32 round=0;round<rounds;++round) {
        const u64 start=u64(round)*(1+warm);
        std::shuffle(methods.begin(),methods.end(),rng);
        for(const auto& m:methods) {
            for(std::size_t k=0;k<evict.size();k+=8) sweep[k]=sweep[k]+1;
            // No input conversion, min/max computation or allocation for
            // the index is allowed before the individual method starts.
            auto v=m.execute({q[start],q.data()+start+1,hits.data(),warm});
            if(v.result!=oracle[start] || !std::equal(hits.begin(),hits.end(),oracle.begin()+start+1))
                throw std::runtime_error("oracle mismatch: "+m.name);
            std::cout<<law<<','<<n<<','<<seed<<','<<round<<','<<isa()<<','<<m.name<<','
                     <<std::fixed<<std::setprecision(2)<<v.build<<','<<v.total-v.build<<','
                     <<v.total<<','<<v.cpu<<','<<v.warm<<','<<v.warm_cpu<<','<<warm<<','
                     <<v.bytes<<','<<v.nodes<<','<<v.cells<<','<<v.read<<','<<v.full<<','
                     <<v.result.d2<<','<<v.result.id<<'\n';
        }
        std::cout.flush();
    }
}
} // namespace

int main(int argc,char** argv) try {
    if(argc<4||argc>6)
        throw std::invalid_argument("usage: first N rounds seed [all|uniform|clustered|skew|off] [raw]");
    auto val=[](const char* s,u64 cap) {
        const auto x=std::stoull(s);
        if(x==0||x>cap) throw std::invalid_argument("invalid size");
        return u32(x);
    };
    u32 n=val(argv[1],1u<<29),rounds=val(argv[2],100000);
    const auto seed=std::stoull(argv[3]);
    const std::string_view law=argc>4?argv[4]:"all";
    const bool raw=argc>5&&std::string_view(argv[5])=="raw";
    std::cout<<"distribution,n,seed,trial,isa,method,build_ns,first_query_ns,total_ns,cpu_ns,"
                "warm_ns,warm_cpu_ns,warm_queries,bytes,nodes,cells,point_lanes,full_distances,d2,id\n";
    if(law=="all") for(auto d:{"uniform","clustered","skew"}) bench(n,rounds,seed,d,raw);
    else bench(n,rounds,seed,law,raw);
} catch(const std::exception& e) {
    std::cerr<<"error: "<<e.what()<<'\n';
    return 1;
}
