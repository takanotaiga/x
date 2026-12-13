// Untimed synthetic differential and work checks. No timing entry point.
#include "qmask_controls.hpp"
#include "qmask_cases.hpp"
#include <iostream>
#include <string>

using namespace xnn;
using namespace xnn::micro;
namespace {
u64 calls=0,valid=0,rejections=0,coverage=0;
void require(bool ok,const char* name) {
    if(!ok) throw std::runtime_error(name);
}
template<std::size_t Q,class F>
void each(Sites p,const Queries<Q>& q,F f) {
    f("bitmap",     [&](Work* w){ return qmask(p,q,w); });
    f("plain-map",  [&](Work* w){ return qmask<false>(p,q,w); });
    f("partial",    [&](Work* w){ return w?control::scalar<true>(p,q,w):control::scalar(p,q); });
#if defined(__AVX512F__)
    f("tile1",  [&](Work* w){ return w?control::tiled<1,true>(p,q,w):control::tiled<1>(p,q); });
    f("tile4",  [&](Work* w){ return w?control::tiled<4,true>(p,q,w):control::tiled<4>(p,q); });
    f("across", [&](Work* w){ return w?control::across<true>(p,q,w):control::across(p,q); });
#endif
}

template<std::size_t Q>
void check(Sites p,const Queries<Q>& q,std::string_view panel={},std::string_view law={},u64 seed=0) {
    const auto gold=control::oracle(p,q);
    Work ref;
    each(p,q,[&](std::string_view name,auto solve) {
        Work w;
        require(solve(nullptr)==gold && solve(&w)==gold,"distance or ID mismatch");
        calls+=2;
        require(w.sites==p.size() && w.exact<=u64(p.size())*Q,"site/distance count");
        if(name=="bitmap") {
            require(w.builds==u64(p.size()>512)+u64(p.size()>8192)+u64(p.size()>65536),"map count");
            require(w.lookups==3*(p.size()-std::min<std::size_t>(512,p.size())),"lookup count");
            ref=w;
        }
        if(name=="plain-map") require(w.exact==ref.exact,"map vector/scalar mismatch");
        if(!panel.empty()) {
            std::cout<<panel<<','<<law<<','<<seed<<','<<p.size()<<','<<Q<<','<<name<<','
                     <<w.sites<<','<<w.exact<<','<<w.lookups<<','<<w.builds<<','<<w.box_inputs<<'\n';
        }
    });
    ++valid;
}

template<std::size_t Q>
void reject(Sites p,const Queries<Q>& q) {
    auto fails=[](auto fn) {
        try { fn(); }
        catch(const std::out_of_range&) { ++rejections; return; }
        throw std::runtime_error("unchecked input");
    };
    fails([&]{control::oracle(p,q);});
    each(p,q,[&](std::string_view,auto fn){
        Work w;
        fails([&]{fn(nullptr);});
        fails([&]{fn(&w);});
    });
}
void bad_inputs() {
    Queries<16> q{};
    std::vector<Point> p(65569,Point{0,0,0});
    // An exact zero winner at ID=0 must not hide subsequent bad sites.
    u32 k=0;
    auto bad=[&] {
        constexpr i32 values[]={upper+1,lower-1,INT32_MAX,INT32_MIN};
        const auto v=values[k%4];
        const auto d=k++%3;
        return Point{d==0?v:0,d==1?v:0,d==2?v:0};
    };
    for(u32 i:{0,1,31,32,511,512,513,517,522,527,528,2047,2048,8191,
               8192,8193,65535,65536,65537,65551,65567,65568}) {
        p[i]=bad();
        reject(p,q);
        p[i]={};
    }
    for(u32 j=0;j<q.size();++j) {
        q[j]=bad();
        reject({},q);
        reject(p,q);
        q[j]={};
    }
    p.resize(545);
    for(u32 i=512;i<528;++i) for(int d=0;d<3;++d) {
        const auto v=(i&1)?INT32_MIN:INT32_MAX;
        p[i]={d==0?v:0,d==1?v:0,d==2?v:0};
        reject(p,q);
        p[i]={};
    }
}

void bin_edges() {
    // Every bin transition at multiple pitch changes. Check both interval
    // endpoints, including the two clipped limits of the coordinate domain.
    for(u32 shift=0;shift<=20;++shift) {
        for(int delta:{-1,0,1}) {
            const auto width=std::min<i64>(upper-i64(lower),(1022ll<<shift)+delta);
            const Point origin={lower,lower,lower};
            const i32 end=i32(lower+width);
            Queries<16> q;
            q.fill(origin);
            q[15]={end,end,end};
            Answers<16> h{};
            for(auto& a:h) a={0,0};
            impl::Map map;
            map.build(q,h);
            const auto ax=map.axes[0];
            require(ax.bin(lower)==1 && ax.bin(end)<=1022,"bin edges");
            require(map.lookup(origin)==32767 && map.lookup(q[15])==32768,"bin endpoints");
            for(i32 b=0;b<=1023;++b) {
                const auto x=i64(lower)+(i64(b)<<ax.shift);
                if(x>=upper) break;
                require(ax.bin(i32(x))==std::min(1023,b+1) &&
                        ax.bin(i32(x)+1)>=ax.bin(i32(x)),"pitch monotonicity");
                if(x!=lower) require(ax.bin(i32(x)-1)==b,"edge monotonicity");
                ++coverage;
            }
        }
    }
    // Every query bit should cover every corner of its clipped cube even
    // when the enclosing map is chosen from unrelated queries.
    stream::Data d(4526047);
    for(int t=0;t<500;++t) {
        Queries<16> q;
        Answers<16> h{};
        for(u32 j=0;j<16;++j) {
            q[j]=d.sample("broad");
            const i64 r=(i64(1)<<(d.rng()%31))-1;
            h[j]={square(r),0};
        }
        impl::Map map;
        map.build(q,h);
        for(u32 j=0;j<16;++j) for(int k=0;k<8;++k) {
            const auto r=i64(stream::impl::floor_radius(h[j].d2));
            auto edge=[&](int axis) {
                return i32(std::clamp<i64>(q[j].axis(axis)+((k>>axis)&1?r:-r),lower,upper));
            };
            require(map.lookup({edge(0),edge(1),edge(2)})&(1u<<j),"clipped corner");
            ++coverage;
        }
    }
}
void suite() {
    bin_edges();
    bad_inputs();
    stream::Data d(3843721);
    Queries<16> q;
    for(auto& a:q) a=d.sample("broad");
    for(u32 n:{0,1,2,15,16,17,31,32,33,63,64,65,95,96,97,511,512,513,
               527,528,529,2047,2048,2049,8191,8192,8193,8208,65535,65536,65537,65552,65555}) {
        auto p=d.generate(n,"broad");
        check(p,q);
        check(p,Queries<1>{q[15]});
        check(p,Queries<4>{q[2],q[6],q[11],q[13]});
    }
    for(auto law:{"uniform","skew","skew30","clustered","plane","line","needle","broad"}) {
        for(int r=0;r<12;++r) {
            auto p=d.generate(513+d.rng()%3500,law);
            for(auto& a:q) a=d.sample(r%3==0?"broad":law);
            check(p,q);
        }
    }
    std::vector<Point> p(65569,{upper,upper,upper});
    q.fill({lower,lower,lower});
    check(p,q); // 3*(2^30-1)^2
    p[65568]=p[65537]=p[8193]=p[519]=q[0];
    check(p,q);
    q.fill({0,0,0});
    p.assign(p.size(),{1,0,0});
    p[0]={-1,0,0};
    check(p,q);
    // The last site is a contender for every query. Perturb each SIMD lane.
    p.resize(545);
    for(u32 k=512;k<528;++k) {
        p[k]={0,0,0}; check(p,q); p[k]={1,0,0};
    }
}
void panels() {
    std::cout<<"panel,law,seed,n,q,method,sites,exact,lookups,builds,box_inputs\n";
    constexpr u64 seed=3866117;
    constexpr u32 n=131089;
    for(auto law:{"uniform","clustered","skew"}) {
        auto f=generate(n,law,seed);
        check(f.p,f.q,"primary",law,seed);
        check(f.p,Queries<1>{f.q[0]},"small",law,seed);
        check(f.p,Queries<4>{f.q[0],f.q[1],f.q[2],f.q[3]},"small",law,seed);
    }
    for(auto law:{"off","ties","late"}) {
        auto f=generate(n,law,seed);
        check(f.p,f.q,"hostile",law,seed);
    }
}
} // namespace
int main() try {
    suite();
    panels();
    std::cerr<<"PASS checked valid cases="<<valid<<" calls="<<calls
             <<" invalid-call rejections="<<rejections<<" geometry checks="<<coverage
             <<" map_bytes="<<sizeof(impl::Map)<<" AVX512F="
#if defined(__AVX512F__)
             <<1
#else
             <<0
#endif
             <<'\n';
} catch(const std::exception& e) {
    std::cerr<<"FAIL: "<<e.what()<<'\n';
    return 1;
}
