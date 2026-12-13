#define XNN_RAW_TYPES_ONLY
// parallel.sh supplies the span-only variant of the paired control headers.
#include <cross.hpp>
#include "data.hpp"
#include "parallel.hpp"
#include <chrono>
#include <ctime>
#include <iostream>
#include <optional>
#include <string>
#include <type_traits>

using namespace xnn;
namespace {
using Clock=std::chrono::steady_clock;
using Time=Clock::time_point;
using Kernel=cross::Kernel;
static_assert(std::is_same_v<cross::Sites,parallel::View>);
static_assert(std::is_same_v<decltype(Kernel::solve),parallel::Kernel>);

Time stamp() {
    std::atomic_signal_fence(std::memory_order_seq_cst);
    const auto t=Clock::now();
    std::atomic_signal_fence(std::memory_order_seq_cst);
    return t;
}
i64 ns(Time a,Time b) {return std::chrono::duration_cast<std::chrono::nanoseconds>(b-a).count();}
std::vector<Kernel> kernels() {
    auto a=cross::kernels2();
    std::vector<Kernel> out(a.begin(),a.end());
#ifdef __AVX512F__
    auto b=cross::kernels512();
    out.insert(out.end(),b.begin(),b.end());
#endif
    return out;
}
bool primary(Kernel k) {
#ifdef __AVX512F__
    return std::string_view(k.name)=="stream8";
#else
    return std::string_view(k.name)=="window";
#endif
}
u64 recount(parallel::View sites,Point q,u32 p,Hit expected) {
    stream::Stats stats;
    Hit h;
    for(u32 part=0;part<p;++part) {
        const u32 a=u64(part)*sites.size()/p,b=u64(part+1)*sites.size()/p;
#ifdef __AVX512F__
        auto t=stream::impl::window<true,4,128,false,8>(sites.subspan(a,b-a),q,&stats);
#else
        auto t=stream::nearest(sites.subspan(a,b-a),q,&stats);
#endif
        if(t.id!=none) h.offer(t.d2,t.id+a);
    }
    if(h!=expected || stats.read!=sites.size() || stats.exact>sites.size())
        throw std::runtime_error("shard work replay failed");
    return stats.exact;
}
void check() {
    parallel::Pool pool(2);
    stream::Data gen(683491);
    auto all=kernels();
    u64 cases=0;
    for(auto k:all) {
        for(auto n:{0,1,17,43,65,129,545,1089,1201,2303,8195}) {
            auto pts=gen.generate(n,"broad");
            Point q=gen.sample("broad");
            auto truth=brute_force(pts,q);
            if(pool.nearest(pts,q,k.solve)!=truth || parallel::launch(pts,q,2,k.solve)!=truth)
                throw std::runtime_error("parallel control mismatch");
            ++cases;
        }
        std::vector<Point> pts(2239,{upper,upper,lower});
        pts[0]={0,0,0};pts[pts.size()/2]={0,0,0};
        for(bool reuse:{false,true}) {
            auto call=[&]{return reuse?pool.nearest(pts,{},k.solve):parallel::launch(pts,{},2,k.solve);};
            pts[1200].x=INT32_MIN;
            bool rejected=false;
            try {(void)call();} catch(const std::out_of_range&) {rejected=true;}
            if(!rejected) throw std::runtime_error("unchecked worker");
            pts[1200].x=upper;
            if(call()!=Hit{0,0}) throw std::runtime_error("invalid state after worker error");
        }
    }
    std::cout<<"ok: "<<cases<<" paired parallel checks plus worker exceptions and ties; "
             <<all.size()<<" kernels\n";
}
struct Run {Kernel k;u32 threads;};
struct Row {
    Run run;
    u32 trial,slot;
    i64 elapsed,cpu;
    Hit hit;
    u64 full;
};
void group(bool reuse,u32 p,u32 n,u32 rounds,u64 seed,std::string_view law) {
    stream::Data gen(seed);
    const auto sites=gen.generate(n,law);
    const parallel::View input=sites;
    const auto queries=gen.generate(rounds,law);
    std::vector<Hit> oracle;
    for(Point q:queries) oracle.push_back(brute_force(sites,q));
    std::vector<u64> evict((128ull<<20)/sizeof(u64),1);
    volatile u64* a=evict.data();
    std::vector<Run> order;
    for(auto k:kernels()) for(auto budget:{1u,p}) order.push_back({k,budget});
    std::mt19937_64 rng(seed+7);
    std::vector<Row> rows;
    rows.reserve(order.size()*rounds);
    // Launch and pool are separate invocations. Launch mode never
    // constructs a pool; existing-pool mode records setup/teardown once.
    std::optional<parallel::Pool> team;
    auto t=stamp();
    if(reuse) team.emplace(p);
    const auto setup=reuse?ns(t,stamp()):0;
    for(u32 rep=0;rep<rounds;++rep) {
        std::shuffle(order.begin(),order.end(),rng);
        const auto q=queries[rep];
        u32 slot=0;
        for(const Run run:order) {
            for(std::size_t i=0;i<evict.size();i+=8) a[i]=a[i]+1;
            const auto c=std::clock();
            auto before=stamp();
            const auto h=run.threads==1 ? run.k.solve(input,q) :
                reuse ? team->nearest(input,q,run.k.solve) : parallel::launch(input,q,p,run.k.solve);
            auto after=stamp();
            const auto cpu=i64(1e9*(std::clock()-c)/CLOCKS_PER_SEC);
            if(h!=oracle[rep]) throw std::runtime_error(std::string("wrong answer: ")+run.k.name);
            const u64 full=primary(run.k)?recount(input,q,run.threads,h):0;
            rows.push_back({run,rep,slot++,ns(before,after),cpu,h,full});
        }
    }
    t=stamp();
    team.reset();
    const auto teardown=reuse?ns(t,stamp()):0;
    for(auto r:rows) {
        std::cout<<law<<','<<n<<','<<seed<<','<<(reuse?"pool":"launch")<<','<<p<<','
                 <<r.trial<<','<<r.slot<<','<<r.run.threads<<','<<r.run.k.isa<<','<<r.run.k.name<<','
                 <<r.elapsed<<','<<r.cpu<<','<<setup<<','<<teardown<<','<<r.hit.d2<<','<<r.hit.id<<',';
        if(primary(r.run.k)) std::cout<<r.full;
        std::cout<<'\n';
    }
    std::cout.flush();
}
} // namespace

int main(int argc,char** argv) try {
    if(argc==1) {check();return 0;}
    auto val=[](const char* s,u32 cap) {
        const auto x=std::stoull(s);
        if(!x || x>cap) throw std::invalid_argument("size out of bounds");
        return u32(x);
    };
    if(argc!=6 || (std::string_view(argv[1])!="pool" && std::string_view(argv[1])!="launch"))
        throw std::invalid_argument("usage: parallel launch|pool P N rounds seed");
    const auto p=val(argv[2],64),n=val(argv[3],1u<<29),rounds=val(argv[4],10000);
    if(p<2) throw std::invalid_argument("benchmark requires a budget of at least two threads");
    const auto seed=std::stoull(argv[5]);
    std::cout<<"distribution,n,seed,mode,budget,trial,slot,threads,isa,method,total_ns,cpu_ns,"
                "pool_setup_ns,pool_teardown_ns,d2,id,full_distances\n";
    for(auto law:{"uniform","clustered","skew"})
        group(std::string_view(argv[1])=="pool",p,n,rounds,seed,law);
} catch(const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
