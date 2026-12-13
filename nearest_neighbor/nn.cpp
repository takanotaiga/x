#include "exact_nn.hpp"
#ifdef XNN_CERTIFIED
#include "certified_grid.hpp"
#endif
#include <functional>
#include <memory>
#include <string>
#include <chrono>
#include <ctime>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <random>
#include <string_view>

using namespace xnn;
struct Flat : FacetGrid {
    explicit Flat(const std::vector<Point>& p,unsigned load):FacetGrid(p,load,false,false){}
};
struct Atlas : FacetGrid {
    explicit Atlas(const std::vector<Point>& p,unsigned load):FacetGrid(p,load,true){}
};
namespace {
using Clock = std::chrono::steady_clock;
double elapsed(Clock::time_point start) {
    return std::chrono::duration<double>(Clock::now()-start).count();
}
// Uniform samples use explicit bits, not implementation-specific distributions.
struct Data {
    std::mt19937_64 rng;
    static constexpr int span = 1<<26;
    std::array<Point,16> centers;
    explicit Data(u64 seed) : rng(seed) {
        for (auto& p:centers) p={uniform()*3/4,uniform()*3/4,uniform()*3/4};
    }
    i32 uniform() { return i32(rng()>>38) - span/2; }
    i32 noise(int shift) {
        i64 s=0;
        for (int i=0;i<6;++i) s+=uniform();
        return static_cast<i32>(s / (1 << shift));
    }
    Point sample(std::string_view dist) {
        if (dist=="uniform") return {uniform(),uniform(),uniform()};
        if (dist=="clustered") {
            if (rng()%20==0) return sample("uniform");
            const auto i = rng()%centers.size();
            const auto c = centers[i];
            const int s = 5 + int(i%4);
            return {c.x+noise(s),c.y+noise(s),c.z+noise(s)};
        }
        if (dist=="skew" || dist=="skew30") {
            auto power=[&] {
                const bool wide=dist=="skew30";
                const i64 width=wide?(i64(1)<<30):span;
                i64 v=wide?i64(rng()>>34):i64(uniform())+span/2;
                v=(v*v)/width; v=(v*v)/width;
                return static_cast<i32>(wide?v-width/2:v);
            };
            return {power(),power(),power()};
        }
        if (dist=="plane") return {uniform(),uniform(),0};
        if (dist=="line") return {uniform(),2,-1};
        if (dist=="needle") return {i32(rng()%5),0,0};
        if (dist=="broad") {
            auto full=[&] { return i32(rng()>>34)+lower; };
            return {full(),full(),full()};
        }
        throw std::invalid_argument("unknown distribution");
    }
    std::vector<Point> generate(std::size_t n, std::string_view dist) {
        std::vector<Point> v(n);
        for (auto& p:v) p=sample(dist);
        return v;
    }
};

void test() {
    u64 cases=0,batch_cases=0;
    auto check=[&](const std::vector<Point>& pts,const std::vector<Point>& queries){
        std::vector<Hit> truth;
        for (Point q:queries) truth.push_back(brute_force(pts,q));
        auto verify=[&](const auto& index) {
            if constexpr (requires { index.nearest_many(queries.data(),queries.size(),truth.data()); }) {
                std::vector<Hit> got(queries.size());
                index.nearest_many(queries.data(),queries.size(),got.data());
                batch_cases+=queries.size();
                if (got!=truth) throw std::runtime_error("batch mismatch");
            }
            for (std::size_t i=0;i<queries.size();++i) {
                Count c;
                if (index.nearest(queries[i],&c)!=truth[i] || index.nearest(queries[i])!=truth[i])
                    throw std::runtime_error("brute force mismatch, n="+std::to_string(pts.size())+
                                             " q="+std::to_string(i));
                cases+=2;
            }
        };
        for (unsigned b:{1,8,32,64}) verify(SimdKdTree(pts,b));
        for (unsigned load:{1,5,8,16,64}) verify(FacetGrid(pts,load));
        verify(Flat(pts,8));
        for (unsigned load:{1,4,64}) verify(Atlas(pts,load));
#ifdef XNN_CERTIFIED
        for (unsigned load:{1,2,4}) verify(CertifiedGrid(pts,load));
#endif
    };
    const std::vector<Point> edge={{lower,lower,lower},{upper,upper,upper},
         {lower,upper,lower},{upper,lower,upper},{0,0,0},{0,0,1},{0,0,-1}};
    check({},edge); check({edge[0]},edge); check(edge,edge);
    check(std::vector<Point>(10000,Point{-13,0,7}),edge);
    std::vector<Point> lattice, gridq;
    for(int x=-4;x<=4;++x)for(int y=-4;y<=4;++y)for(int z=-4;z<=4;++z)
        lattice.push_back({x*2,y*2,z*2});
    for(int x=-9;x<=9;++x)for(int y=-9;y<=9;++y)for(int z=-9;z<=9;++z)
        gridq.push_back({x,y,z});
    check(lattice,gridq);
    for (u64 seed=0; seed<3; ++seed) {
        Data d(seed);
        for (auto dist:{"uniform","clustered","skew","skew30","needle","plane","line","broad"}) {
            for (u32 n:{1,7,8,9,64,65,255,1234,4096}) {
                auto p=d.generate(n,dist);
                auto q=d.generate(160,dist);
                auto outer=d.generate(32,"broad");
                q.insert(q.end(),outer.begin(),outer.end());
                q.insert(q.end(),edge.begin(),edge.end());
                q.insert(q.end(),p.begin(),p.begin()+std::min<u32>(n,12));
                check(p,q);
            }
        }
    }
    for (auto bad:{Point{lower-1,0,0},Point{0,0,upper+1}}) {
        bool rejected=false;
        try { (void)FacetGrid({bad}); } catch (const std::out_of_range&) { rejected=true; }
        if (!rejected) throw std::runtime_error("accepted invalid data");
        rejected=false;
        try { (void)SimdKdTree(edge).nearest(bad); } catch (const std::out_of_range&) { rejected=true; }
        if (!rejected) throw std::runtime_error("accepted invalid query");
    }
    std::cout<<"ok: "<<cases<<" scalar-API and "<<batch_cases<<" batch-API brute-force comparisons; "<<isa()<<"\n";
}

u64 hash_hits(const std::vector<Hit>& hits) {
    u64 h=1469598103934665603ull;
    for(auto a:hits) h=((h^a.id)*1099511628211ull^u64(a.d2))*1099511628211ull;
    return h;
}
double median(std::vector<double> v) {
    std::sort(v.begin(),v.end());
    return (v[v.size()/2]+v[(v.size()-1)/2])*0.5;
}

struct Run {
    std::string name;
    double build_ms, build_cpu_ms;
    std::size_t bytes;
    std::function<void(Hit*)> run;
    std::function<Count()> inspect;
    std::vector<double> warm, fresh, warm_cpu, fresh_cpu;
};

void benchmark(u32 n,u32 queries,unsigned repeats,u64 seed,std::string_view dist) {
    Data data(seed);
    auto points=data.generate(n,dist=="off"?"clustered":dist);
    auto q=data.generate(queries,dist=="off"?"uniform":dist);
    std::vector<Hit> reference(q.size()),hits(q.size());
    std::vector<Run> runs;
    auto add = [&]<class Index>(std::string name,u32 param) {
        const auto cpu_start=std::clock();
        auto t=Clock::now();
        auto tree=std::make_shared<Index>(points,param);
        double ms=elapsed(t)*1e3;
        const double cpu_ms=1e3*(std::clock()-cpu_start)/CLOCKS_PER_SEC;
        std::function<Count()> inspect=[tree,&q,&reference] {
            Count c;
            for(std::size_t i=0;i<q.size();++i)
                if(tree->nearest(q[i],&c)!=reference[i])
                    throw std::runtime_error("instrumented result mismatch");
            return c;
        };
        runs.push_back({name,ms,cpu_ms,tree->bytes(),[tree,&q](Hit* dst) {
            for(std::size_t i=0;i<q.size();++i) dst[i]=tree->nearest(q[i]);
        },inspect,{},{},{},{}});
        // Don't time a second identical loop for the non-cached grids.
        if constexpr(!std::is_same_v<Index,FacetGrid> && !std::is_same_v<Index,Flat> &&
#ifndef XNN_KD_BATCH
                     !std::is_same_v<Index,SimdKdTree> &&
#endif
                     requires(const Index& ix) { ix.nearest_many(q.data(),q.size(),hits.data()); }) {
            runs.push_back({name+"-batch",ms,cpu_ms,tree->bytes(),[tree,&q](Hit* dst) {
                tree->nearest_many(q.data(),q.size(),dst);
            },inspect,{},{},{},{}});
        }
    };
    for (u32 b:{8,16,32,64,128,256})
        add.operator()<SimdKdTree>("kd"+std::to_string(b),b);
    add.operator()<Flat>("flat8",8);
    add.operator()<FacetGrid>("facet8",8);
    add.operator()<Atlas>("atlas4",4);
#ifdef XNN_CERTIFIED
    add.operator()<CertifiedGrid>("cert1",1);
#endif
    runs[0].run(reference.data());
    const std::size_t checked=u64(n)*queries<=2000000?q.size():std::min<std::size_t>(64,q.size());
    for(std::size_t k=0;k<checked;++k)
        if(brute_force(points,q[k])!=reference[k]) throw std::runtime_error("oracle mismatch");
    auto hash=hash_hits(reference);
    // Conditioning, not a hardware cache flush. Every method sees exactly
    // the same point and query arrays. Re-randomize execution order per round.
    std::vector<u64> evict(128ull*1024*1024/sizeof(u64),1);
    volatile u64* ptr=evict.data();
    std::vector<unsigned> order;
    for(unsigned i=0;i<runs.size();++i) order.push_back(i);
    std::mt19937_64 rng(seed+1);
    for(unsigned round=0;round<repeats;++round) {
        std::shuffle(order.begin(),order.end(),rng);
        for(auto idx:order) {
            auto& r=runs[idx];
            auto pass=[&](std::vector<double>& cpu) {
                const auto cpu_start=std::clock();
                auto start=Clock::now();
                r.run(hits.data());
                double ns=elapsed(start)*1e9/queries;
                cpu.push_back(1e9*(std::clock()-cpu_start)/CLOCKS_PER_SEC/queries);
                if(hits!=reference) throw std::runtime_error("result mismatch: "+r.name);
                return ns;
            };
            for(std::size_t j=0;j<evict.size();j+=8) ptr[j]=ptr[j]+1;
            r.fresh.push_back(pass(r.fresh_cpu));
            r.warm.push_back(pass(r.warm_cpu));
        }
    }
    for(const auto& r:runs) {
        const Count c=r.inspect();
        auto per=[queries](u64 k){return double(k)/queries;};
        std::cout<<dist<<','<<n<<','<<queries<<','<<seed<<','<<repeats<<','<<isa()<<','<<r.name<<','
                 <<std::fixed<<std::setprecision(3)<<r.build_ms<<','<<median(r.fresh)<<','
                 <<median(r.warm)<<','<<r.bytes<<','<<per(c.nodes)<<','<<per(c.cells)<<','
                 <<per(c.points)<<','<<per(c.lanes)<<','<<per(c.fallback)<<','<<hash<<','
                 <<r.build_cpu_ms<<','<<median(r.fresh_cpu)<<','<<median(r.warm_cpu)<<std::endl;
    }
}
} // namespace

int main(int argc,char** argv) try {
    if (argc==2 && std::string_view(argv[1])=="--test") { test(); return 0; }
    if (argc>6) throw std::invalid_argument("usage: nn [N [Q [repetitions [seed [distribution]]]]]");
    auto pos=[](const char* arg) {
        auto v=std::stoull(arg);
        if (v==0 || v>(1u<<29)) throw std::invalid_argument("positive size out of range");
        return static_cast<u32>(v);
    };
    const u32 n=argc>1?pos(argv[1]):262144, q=argc>2?pos(argv[2]):65536;
    const unsigned repeats=argc>3?pos(argv[3]):5;
    const u64 seed=argc>4?std::stoull(argv[4]):937;
    std::cout<<"distribution,n,queries,seed,repeats,isa,index,build_ms,evicted_ns,warm_ns,bytes,"
                "nodes_q,cells_q,points_q,lanes_q,fallback,hash,build_cpu_ms,evicted_cpu_ns,warm_cpu_ns\n";
    if (argc==6) benchmark(n,q,repeats,seed,argv[5]);
    else for(auto dist:{"uniform","clustered","skew"}) benchmark(n,q,repeats,seed,dist);
    return 0;
} catch(const std::exception& e) {
    std::cerr<<"error: "<<e.what()<<"\n";
    return 1;
}
