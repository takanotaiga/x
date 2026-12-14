// Compile via build.sh: only container signatures change in stock controls.
#include <cross.hpp>
#include <compact.hpp>
#include "data.hpp"
#include "dual16.hpp"
#include "tickets.hpp"
#include <chrono>
#include <ctime>
#include <iostream>
#include <optional>
#include <string>
#include <type_traits>

using namespace xnn;
namespace {
using tickets::View;
using tickets::Pool;
using Clock=std::chrono::steady_clock;
using Time=Clock::time_point;
static_assert(std::is_same_v<View,cross::Sites>);

Time stamp() {
    std::atomic_signal_fence(std::memory_order_seq_cst);
    auto t=Clock::now();
    std::atomic_signal_fence(std::memory_order_seq_cst);
    return t;
}
i64 delta(Time a,Time b) {return std::chrono::duration_cast<std::chrono::nanoseconds>(b-a).count();}
enum class Method {Claim,Fixed,Serial,Carry,Half,Kd,Grid,Flat};
struct Entry {Method method; std::string name; decltype(cross::Kernel::solve) kernel=nullptr;};

std::vector<Entry> methods() {
    std::vector<Entry> out{
        {Method::Carry,"tickets"}, {Method::Half,"halves"},
        {Method::Kd,"kd256"}, {Method::Grid,"compact24"}, {Method::Flat,"flat8"}
    };
    auto add=[&](cross::Kernel k) {
        const std::string name=std::string(k.isa)+"/"+k.name;
        out.push_back({Method::Fixed,"fixed/"+name,k.solve});
        out.push_back({Method::Claim,"claim/"+name,k.solve});
        out.push_back({Method::Serial,"serial/"+name,k.solve});
    };
    for(auto k:cross::kernels2()) add(k);
    for(auto k:cross::kernels512()) add(k);
    add({"AVX512BW+BMI2","dual16",[](const View& p,Point q){
        return stream::diagnostic::pass<true>(p,q);
    }});
    return out;
}
struct IndexSlot {
    std::optional<SimdKdTree> kd;
    std::optional<stream::Compact> compact;
    std::optional<FacetGrid> flat;
    i64 build=0;
    Hit indexed(Method method,View span,Point q) {
        const auto a=stamp();
        if(method==Method::Kd) kd.emplace(span,256);
        else if(method==Method::Grid) compact.emplace(span,24);
        else flat.emplace(span,8,false,false);
        build=delta(a,stamp());
        if(kd) return kd->nearest(q);
        if(compact) return compact->nearest(q);
        return flat->nearest(q);
    }
};
struct Row {
    Hit hit;
    std::array<u32,2> counts{};
    i64 elapsed=0,cpu=0,build0=0,build1=0;
};
Row run(const Entry& e,View p,Point q,Pool* pool) {
    Row r;
    // Empty holders use no allocations. Keep built indexes alive until
    // after the first-answer timer, just as for a future reusable index.
    IndexSlot lane[2];
    auto control=[&](u32 i,View part,Point center,u32 offset,Hit& best) {
        const Hit h=e.kernel ? e.kernel(part,center) : lane[i].indexed(e.method,part,center);
        if(h.id!=none) best.offer(h.d2,offset+h.id);
    };
    const auto c=std::clock();
    const auto a=stamp();
    switch(e.method) {
    case Method::Carry:
        r.hit=pool?pool->nearest(p,q,&r.counts):tickets::launch(p,q,&r.counts);
        break;
    case Method::Half:
        r.hit=tickets::impl::execute<true>(pool,p,q,tickets::impl::Carry{},&r.counts);
        break;
    case Method::Serial:
        r.hit=e.kernel(p,q);
        r.counts={u32(p.size()),0};
        break;
    case Method::Claim:
        r.hit=tickets::impl::execute(pool,p,q,control,&r.counts);
        break;
    default:
        r.hit=tickets::impl::execute<true>(pool,p,q,control,&r.counts);
    }
    const auto b=stamp();
    r.cpu=i64(1e9*(std::clock()-c)/CLOCKS_PER_SEC);
    r.elapsed=delta(a,b);
    r.build0=lane[0].build;
    r.build1=lane[1].build;
    if(r.counts[0]+r.counts[1]!=p.size()) throw std::runtime_error("missing sites");
    return r;
}
void checks() {
    Pool pool;
    auto entries=methods();
    stream::Data gen(491976);
    u32 valid=0,invalid=0;
    for(auto* t:{&pool,static_cast<Pool*>(nullptr)}) {
        for(auto n:{0u,3u,33u,529u,tickets::tile*2+43}) {
            auto p=gen.generate(n,"broad");
            auto q=gen.sample("broad");
            if(n>1) p[0]=p[n/2]=q;
            const auto want=brute_force(p,q);
            for(const auto& e:entries) {
                if(run(e,p,q,t).hit!=want) throw std::runtime_error(e.name+" wrong");
                ++valid;
            }
            if(n<2) continue;
            p.back().z=INT32_MIN;
            for(const auto& e:entries) {
                try {run(e,p,q,t);throw std::runtime_error(e.name+" invalid");}
                catch(const std::out_of_range&) {++invalid;}
            }
        }
    }
    std::cout<<entries.size()<<" methods, "<<valid<<" valid, "<<invalid<<" checked errors\n";
}
void group(bool reuse,u32 n,u64 seed,std::string_view law,u32 rounds) {
    auto entries=methods();
    stream::Data data(seed);
    const auto p=data.generate(n,law),queries=data.generate(rounds,law);
    std::vector<Hit> expected;
    for(auto q:queries) expected.push_back(brute_force(p,q));
    std::mt19937_64 rng(seed+547);
    struct Sample {u32 trial,order;std::string method;Row result;};
    std::vector<Sample> results;
    results.reserve(rounds*entries.size());
    std::optional<Pool> pool;
    auto t=stamp();
    if(reuse) pool.emplace();
    const auto init=reuse?delta(t,stamp()):0;
    for(u32 r=0;r<rounds;++r) {
        std::shuffle(entries.begin(),entries.end(),rng);
        u32 pos=0;
        for(const auto& e:entries) {
            // Flush every payload cache line, including the last partial
            // one. The first address need not be cache-line aligned.
            const auto* b=reinterpret_cast<const char*>(p.data());
            const auto bytes=p.size()*sizeof(Point);
            for(std::size_t i=0;i<bytes;i+=64) _mm_clflushopt(const_cast<char*>(b+i));
            _mm_clflushopt(const_cast<char*>(b+bytes-1));
            _mm_mfence();
            const auto out=run(e,p,queries[r],reuse?&*pool:nullptr);
            if(out.hit!=expected[r]) throw std::runtime_error("oracle mismatch: "+e.name);
            results.push_back({r,pos++,e.name,out});
        }
    }
    t=stamp();
    pool.reset();
    const auto stop=reuse?delta(t,stamp()):0;
    for(auto& s:results) {
        auto& m=s.result;
        std::cout<<(reuse?"pool":"cold")<<','<<n<<','<<law<<','<<seed<<','<<s.trial<<','
                 <<s.order<<','<<s.method<<','<<m.elapsed<<','<<m.cpu<<','<<init<<','<<stop
                 <<','<<m.counts[0]<<','<<m.counts[1]<<','<<m.build0<<','<<m.build1<<','
                 <<m.hit.d2<<','<<m.hit.id<<'\n';
    }
    std::cout.flush();
}
} // namespace
int main(int argc,char** argv) try {
    if(argc==1) {checks();return 0;}
    if(argc!=5) throw std::runtime_error("bench cold|pool N seed rounds");
    const auto mode=std::string_view(argv[1]);
    const u64 n=std::stoull(argv[2]),seed=std::stoull(argv[3]),rounds=std::stoull(argv[4]);
    if((mode!="cold"&&mode!="pool")||!n||n>(1u<<29)||!rounds||rounds>10000)
        throw std::invalid_argument("invalid benchmark arguments");
    std::cout<<"mode,n,law,seed,trial,slot,method,ns,cpu_ns,setup_ns,stop_ns,caller,worker,"
               "build_caller_ns,build_worker_ns,d2,id\n";
    for(auto law:{"broad","skew30"}) group(mode=="pool",u32(n),seed,law,u32(rounds));
} catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
