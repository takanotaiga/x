#include "column_controls.hpp"
#include "data.hpp"
#include <atomic>
#include <chrono>
#include <ctime>
#include <iostream>
#include <iomanip>
#include <string>
using namespace xnn;
using namespace xnn::columns;
namespace {
struct Cols {
    std::vector<i32> x,y,z;
    void add(Point p) {x.push_back(p.x);y.push_back(p.y);z.push_back(p.z);}
    View view() const {return {x,y,z};}
};
Result exhaustive(View v,Point q) {
    using Big=unsigned __int128;
    Big best=~Big(0);
    u32 id=none;
    for(u32 i=0,n=v.count();i<n;++i) {
        auto sq=[](i32 a,i32 b) {
            __int128 u=i64(a)-b;
            return static_cast<unsigned __int128>(u*u);
        };
        Big total=Big(sq(v.x[i],q.x))+sq(v.y[i],q.y)+sq(v.z[i],q.z);
        if(total<best) {best=total; id=i;}
    }
    return {u64(best),u32(best>>64),id};
}
struct Method {const char* name;Result(*solve)(View,Point);};
template<bool Adaptive,u32 Wave,u32 Ahead,bool ScalarY=false,bool Align=false,bool Branchless=false>
Result screen(View p,Point q) {
    return impl::run<false,Adaptive,Wave,Ahead,ScalarY,Align,Branchless>(p,q,nullptr);
}
std::vector<Method> methods() {
    return {
        {"full",controls::full<0>},
        {"full512",controls::full<512>},
        {"full1024",controls::full<1024>},
        {"full2048",controls::full<2048>},
        {"partial",controls::partial},
        {"cube512",controls::cube<512>},
        {"cube1024",controls::cube<1024>},
        {"slab",screen<false,1,1024,true>},
        {"slab-pf",screen<false,32,1024,true>},
        {"two",screen<false,1,1024>},
        {"adaptive",screen<true,1,1024>},
        {"fixed",screen<false,128,2048,false,true,true>},
        {"branched",screen<true,128,2048,false,true,false>},
        {"rivet",[](View v,Point q){return nearest(v,q);}},
    };
}
void check() {
    std::mt19937_64 rng(718);
    auto random=[&]() {auto v=[&] {return std::bit_cast<i32>(u32(rng()));}; return Point{v(),v(),v()};};
    const std::vector<Point> edge={{INT32_MIN,INT32_MIN,INT32_MIN},{INT32_MAX,INT32_MAX,INT32_MAX},
        {INT32_MIN,INT32_MAX,INT32_MIN},{INT32_MAX,INT32_MIN,INT32_MAX},{0,0,0},{1,0,0},{-1,0,0}};
    auto all=methods();
    u64 num=0;
    auto verify=[&](const Cols& x,Point q) {
        const auto v=x.view();
        auto truth=exhaustive(v,q);
        for(auto m:all) if(m.solve(v,q)!=truth) throw std::runtime_error(std::string("mismatch: ")+m.name);
        Counts c;
        if(nearest(v,q,&c)!=truth || nearest(v,q)!=truth || c.first!=v.x.size() ||
           c.full>c.second || c.second>c.first || c.full!=c.third) throw std::runtime_error("counter error");
        ++num;
    };
    for(auto p:edge) for(auto n:{1,8,16,32,64,127,128,255,256,8193}) {
        Cols x;
        for(int i=0;i<n;++i) x.add(p);
        for(auto q:edge) verify(x,q);
    }
    for(int k=0;k<257;++k) {
        Cols x;
        for(int i=0;i<257;++i)
            x.add(i==k?Point{1,0,0}:i==(k+17)%257?Point{0,-1,0}:Point{3,4,5});
        verify(x,{0,0,0});
    }
    for(int seed:{937,315739,452291}) {
        stream::Data data(seed);
        for(auto law:{"uniform","skew","clustered","plane","line","needle","skew30","wide"})
            for(int n:{0,1,7,8,9,15,16,17,31,32,33,63,64,65,79,80,81,127,128,129,511,512,513,4099}) {
                auto draw=[&]{return std::string_view(law)=="wide"?random():data.sample(law);};
                Cols x;
                for(int i=0;i<n;++i) x.add(draw());
                for(auto q:edge) verify(x,q);
                for(int j=0;j<25;++j) verify(x,draw());
            }
    }
    // Exercise endpoints and both carries against a direct wide reference.
    for(u64 r:{0ull,1ull,65535ull,2147483647ull,4294967294ull,4294967295ull}) {
        auto d=r*r;
        if(impl::radius({d,0,1})!=r || (d && impl::radius({d-1,0,1})!=r-1))
            throw std::runtime_error("integer radius invariant");
    }
    if(impl::radius({UINT64_MAX,0,1})!=UINT32_MAX || impl::radius({0,1,1})!=UINT32_MAX)
        throw std::runtime_error("wide radius");
    // Independent offsets must not require alignment or hidden padding.
    for(u32 i=0;i<16;++i) for(u32 j=0;j<16;++j) {
        Cols arr;
        for(int t=0;t<2119;++t) arr.add(random());
        const View v={Column(arr.x).subspan(i,2097),Column(arr.y).subspan(j,2097),
                      Column(arr.z).subspan((i+j)%16,2097)};
        auto q=random();
        auto truth=exhaustive(v,q);
        for(auto m:all) if(m.solve(v,q)!=truth) throw std::runtime_error("alignment");
        ++num;
    }
    std::array<i32,1> one{};
    for(auto m:all) {
        try {(void)m.solve({one,{},one},{});} catch(const std::invalid_argument&) {continue;}
        throw std::runtime_error("unequal column lengths");
    }
    std::cout<<"ok: "<<num<<" queries vs 128-bit exhaustive oracle; "<<all.size()<<" kernels; "<<isa()<<"\n";
}
using Clock=std::chrono::steady_clock;
using Time=Clock::time_point;
Time stamp() {
    std::atomic_signal_fence(std::memory_order_seq_cst);
    auto t=Clock::now();
    std::atomic_signal_fence(std::memory_order_seq_cst);
    return t;
}
double ns(Time a,Time b) {return std::chrono::duration<double,std::nano>(b-a).count();}
void bench(u32 n,u32 rounds,u64 seed,std::string_view law) {
    stream::Data data(seed);
    Cols cloud; for(u32 i=0;i<n;++i) cloud.add(data.sample(law));
    const auto p=cloud.view();
    constexpr u32 warm=16;
    const auto q=data.generate(u64(rounds)*(1+warm),law);
    std::vector<Result> oracle;
    for(Point a:q) oracle.push_back(exhaustive(p,a));
    std::vector<u64> evict(128ull*1024*1024/sizeof(u64),1);
    volatile u64* sweep=evict.data();
    std::array<Result,warm> hits;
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
            Counts counts;
            if(std::string_view(m.name)=="rivet" && nearest(p,q[start],&counts)!=result)
                throw std::runtime_error("work counter mismatch");
            std::cout<<law<<','<<n<<','<<seed<<','<<round<<','<<slot++<<','<<isa()<<','<<m.name<<','
                     <<std::fixed<<std::setprecision(2)<<ns(t0,t1)<<','<<cpu_ns<<','
                     <<ns(a,b)/warm<<','<<warm_cpu<<','<<warm<<','
                     <<result.high<<','<<result.low<<','<<result.id;
            if(counts.first) std::cout<<','<<counts.first<<','<<counts.second<<','<<counts.third;
            else std::cout<<",,,";
            std::cout<<'\n';
        }
        std::cout.flush();
    }
}
} // namespace

int main(int argc,char** argv) try {
    if(argc==1) {check();return 0;}
    if(argc!=4) throw std::invalid_argument("usage: col [N rounds seed]");
    auto val=[](const char* s,u64 cap) {
        const auto x=std::stoull(s);
        if(x==0||x>cap) throw std::invalid_argument("invalid size");
        return u32(x);
    };
    u32 n=val(argv[1],1u<<29),rounds=val(argv[2],100000);
    const auto seed=std::stoull(argv[3]);
    std::cout<<"distribution,n,seed,trial,slot,isa,method,total_ns,cpu_ns,"
                "warm_ns,warm_cpu_ns,warm_queries,high,low,id,first_axis,second_axis,third_axis\n";
    for(auto d:{"uniform","clustered","skew"}) bench(n,rounds,seed,d);
} catch(const std::exception& e) {
    std::cerr<<"error: "<<e.what()<<'\n';
    return 1;
}
