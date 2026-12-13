#include "exact_nn.hpp"
#include <chrono>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <random>
#include <string_view>

using namespace xnn;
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
        if (dist=="skew") {
            auto power=[&] {
                i64 v = uniform() + span/2;
                v = (v*v)/span; v = (v*v)/span;
                return static_cast<i32>(v);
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
    u64 cases=0;
    auto check=[&](const std::vector<Point>& pts,const std::vector<Point>& queries){
        std::vector<Hit> truth;
        for (Point q:queries) truth.push_back(brute_force(pts,q));
        auto verify=[&](const auto& index) {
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
        for (auto dist:{"uniform","clustered","skew","needle","plane","line","broad"}) {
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
    std::cout<<"ok: "<<cases<<" brute-force comparisons; "<<isa()<<"\n";
}

u64 hash_hits(const std::vector<Hit>& hits) {
    u64 h=1469598103934665603ull;
    for(auto a:hits) h=((h^a.id)*1099511628211ull^u64(a.d2))*1099511628211ull;
    return h;
}
struct Result {
    std::string name;
    double ms;
    double warm_ns;
    double fresh_ns;
    std::size_t bytes;
    Count c;
    u64 hash;
};
double median(std::vector<double> v) {
    std::sort(v.begin(),v.end());
    return (v[v.size()/2]+v[(v.size()-1)/2])*0.5;
}
template<class Index>
Result measure(std::string name,u32 param,const std::vector<Point>& pts,
               const std::vector<Point>& q,const unsigned repeats,std::vector<Hit>& reference) {
    auto t=Clock::now();
    Index tree(pts,param);
    double build=elapsed(t)*1e3;
    std::vector<Hit> hits(q.size());
    auto pass=[&] {
        auto begin=Clock::now();
        for(std::size_t i=0;i<q.size();++i) hits[i]=tree.nearest(q[i]);
        return elapsed(begin)*1e9/q.size();
    };
    // Cache conditioning is deliberately disclosed, not a hardware flush.
    std::vector<std::uint64_t> evict(128ull*1024*1024/sizeof(u64),1);
    volatile u64* ptr=evict.data();
    std::vector<double> warm,cold;
    for(unsigned i=0;i<repeats;++i) {
        for(std::size_t j=0;j<evict.size();j+=8) ptr[j]=ptr[j]+1;
        cold.push_back(pass());
        if (reference.empty()) {
            reference=hits;
            for(std::size_t k=0;k<std::min<std::size_t>(64,q.size());++k)
                if(brute_force(pts,q[k])!=hits[k]) throw std::runtime_error("oracle mismatch");
        }
        if(hits!=reference) throw std::runtime_error("fresh result mismatch: "+name);
        warm.push_back(pass());
        if(hits!=reference) throw std::runtime_error("warm result mismatch: "+name);
    }
    Count count;
    for(std::size_t i=0;i<q.size();++i)
        if(tree.nearest(q[i],&count)!=reference[i]) throw std::runtime_error("instrumented mismatch");
    return {name,build,median(warm),median(cold),tree.bytes(),count,hash_hits(hits)};
}
void benchmark(u32 n,u32 queries,unsigned repeats,u64 seed,std::string_view dist) {
    Data data(seed);
    auto points=data.generate(n,dist);
    auto q=data.generate(queries,dist);
    std::vector<Hit> reference;
    auto row=[&](const Result& r) {
        auto per=[queries](u64 k){return double(k)/queries;};
        std::cout<<dist<<','<<n<<','<<queries<<','<<seed<<','<<repeats<<','<<isa()<<','<<r.name<<','
                 <<std::fixed<<std::setprecision(3)<<r.ms<<','<<r.fresh_ns<<','<<r.warm_ns<<','
                 <<r.bytes<<','<<per(r.c.nodes)<<','<<per(r.c.cells)<<','<<per(r.c.points)<<','
                 <<per(r.c.lanes)<<','<<r.hash<<std::endl;
    };
    for (u32 b:{8,16,32,64,128}) row(measure<SimdKdTree>("kd"+std::to_string(b),b,points,q,repeats,reference));
    row(measure<FacetGrid>("facet8",8,points,q,repeats,reference));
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
                "nodes_q,cells_q,points_q,lanes_q,hash\n";
    if (argc==6) benchmark(n,q,repeats,seed,argv[5]);
    else for(auto dist:{"uniform","clustered","skew"}) benchmark(n,q,repeats,seed,dist);
    return 0;
} catch(const std::exception& e) {
    std::cerr<<"error: "<<e.what()<<"\n";
    return 1;
}
