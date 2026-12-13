#include "trusted32_controls.hpp"
#include "binary32_oracle.hpp"
#include <atomic>
#include <chrono>
#include <ctime>
#include <iomanip>
#include <iostream>
#include <random>
#include <string>
#include <string_view>
#include <vector>
using namespace xnn::binary32;
namespace {
using trusted::Counts;
using trusted::nearest_assuming_finite;
namespace trust=trusted::impl;
namespace unchecked=trusted::controls;
using Kernel=Hit (*)(View,Point,Counts*);
struct Method {const char* name;Kernel fast,tracked;};
constexpr Method methods[]={
    {"rivet",trust::scan<false>,trust::scan<true>},
    {"full",unchecked::branch<false,false>,unchecked::branch<true,false>},
    {"partial",unchecked::branch<false,true>,unchecked::branch<true,true>},
#if defined(__AVX512F__) || defined(__AVX2__)
    {"simd",unchecked::simd<false,0>,unchecked::simd<true,0>},
    {"simd512",unchecked::simd<false,512>,unchecked::simd<true,512>},
    {"simd2048",unchecked::simd<false,2048>,unchecked::simd<true,2048>},
    {"cube",unchecked::cube<false,0>,unchecked::cube<true,0>},
    {"cube512",unchecked::cube<false,512>,unchecked::cube<true,512>},
    {"cube2048",unchecked::cube<false,2048>,unchecked::cube<true,2048>},
#endif
    {"slab",trust::scan<false,false,1,0,true>,trust::scan<true,false,1,0,true>},
    {"slab2048",trust::scan<false,false,1,2048,true>,trust::scan<true,false,1,2048,true>},
    {"two",trust::scan<false,false,1>,trust::scan<true,false,1>},
    {"adaptive",trust::scan<false,true,1>,trust::scan<true,true,1>},
    {"fixed",trust::scan<false,false>,trust::scan<true,false>},
    {"branched",trust::scan<false,true,128,2048,false,false>,trust::scan<true,true,128,2048,false,false>},
};
#if defined(__AVX512F__)
constexpr auto isa="AVX512";
#elif defined(__AVX2__)
constexpr auto isa="AVX2";
#else
constexpr auto isa="portable";
#endif

struct Sites {
    std::vector<float> x,y,z;
    View view() const {return {x,y,z};}
    void push(Point a){x.push_back(a.x);y.push_back(a.y);z.push_back(a.z);}
};
struct Data {
    std::mt19937_64 gen;
    std::array<Point,16> centers{};
    explicit Data(u64 seed):gen(seed) {
        for(auto& c:centers) c={uniform()*.75f,uniform()*.75f,uniform()*.75f};
    }
    float unit(){return float(gen()>>40)*0x1p-24f;}
    float uniform(){return 2.f*unit()-1.f;}
    float power(){const float x=unit(),y=x*x;return y*y;}
    float noise(u32 k) {
        float t=0;
        for(int i=0;i<6;++i) t+=uniform();
        return t/float(32u<<k);
    }
    float wide() {
        for(;;) {
            const auto b=u32(gen());
            if((b&0x7f800000u)!=0x7f800000u) return std::bit_cast<float>(b);
        }
    }
    float tiny(){return std::bit_cast<float>(u32(gen())&0x80ffffffu);}
    Point sample(std::string_view law) {
        if(law=="uniform") return {uniform(),uniform(),uniform()};
        if(law=="clustered") {
            if(gen()%20==0) return sample("uniform");
            const u32 j=gen()%16,k=j%4;
            auto c=centers[j];
            return {c.x+noise(k),c.y+noise(k),c.z+noise(k)};
        }
        if(law=="skew") return {power(),power(),power()};
        if(law=="tiny") return {tiny(),tiny(),tiny()};
        if(law=="line") return {uniform(),-0.f,0.f};
        if(law=="broad") return {wide(),wide(),wide()};
        throw std::invalid_argument("unknown law");
    }
    Sites make(u32 n,std::string_view law) {
        Sites s;
        s.x.reserve(n);s.y.reserve(n);s.z.reserve(n);
        for(u32 i=0;i<n;++i) s.push(sample(law));
        return s;
    }
};
template<typename T>
u32 naive(View p,Point q) {
    u32 id=none;
    T score=0;
    for(u32 i=0;i<p.x.size();++i) {
        const T x=T(p.x[i])-T(q.x),y=T(p.y[i])-T(q.y),z=T(p.z[i])-T(q.z);
        const T d=(x*x+y*y)+z*z;
        if(id==none || d<score){id=i;score=d;}
    }
    return id;
}
void check() {
    if(!detail::filtered_environment()) throw std::runtime_error("check needs default startup FP state");
    u64 cases=0;
    auto verify=[&](View p,Point q) {
        const auto h=oracle::brute(p,q);
        if(nearest_assuming_finite(p,q)!=h) throw std::runtime_error("public method mismatch");
        for(auto m:methods) {
            Counts counts;
            auto a=m.fast(p,q,nullptr),b=m.tracked(p,q,&counts);
            if(a!=h || b!=h || (!p.x.empty() && !counts.dyadics) ||
               counts.second>p.x.size() || counts.third>counts.second ||
               counts.estimates>counts.third || counts.first_axis==counts.second_axis)
                throw std::runtime_error("oracle mismatch at case "+std::to_string(cases)+" in "+m.name);
            if(!detail::filtered_environment() && counts.dyadics!=p.x.size())
                throw std::runtime_error("nondefault exact fallback missed");
        }
        ++cases;
        return h;
    };
    auto reject=[](View p,Point q) {
        for(auto m:methods) {
            try {(void)m.fast(p,q,nullptr);}
            catch(const std::domain_error&){continue;}
            throw std::runtime_error("accepted nonfinite: "+std::string(m.name));
        }
    };
    const float small=std::bit_cast<float>(1u),top=std::numeric_limits<float>::max();
    auto fixture=[&](const char* name,Point a,Point b,Point q,u32 f,u32 d) {
        Sites sites;
        sites.push(a);sites.push(b);
        auto p=sites.view();
        auto h=verify(p,q);
        if(h.id!=1 || naive<float>(p,q)!=f || naive<double>(p,q)!=d)
            throw std::runtime_error("invalid adversarial fixture");
        std::cout<<name<<": naive32="<<f<<" naive64="<<d<<" exact="<<h.id<<"\n";
    };
    fixture("subnormal-square",{2*small,0,0},{small,0,0},{},0,1);
    fixture("overflow",{top,top,top},{top,0,0},{},0,1);
    fixture("lost-term",{1,0x1p-30f,0},{1,0,0},{},0,0);
    fixture("lost-difference",{0,0,0},{1,0,0},{top,0,0},0,0);
    // Screen edge cases: retain equality across the final vector block,
    // recover the exact winner that both naive reductions round away.
    for(auto n:{40u,41u,48u,49u,64u,65u,99u}) {
        Sites s;
        for(u32 j=0;j<n;++j) s.push({1,0x1p-30f,0});
        s.y.back()=0;
        Counts stats;
        if(verify(s.view(),{}).id!=n-1 || nearest_assuming_finite(s.view(),{},&stats).id!=n-1 ||
           !stats.ambiguous || naive<float>(s.view(),{})!=0 || naive<double>(s.view(),{})!=0)
            throw std::runtime_error("lost overlap or unused vector lanes");
    }
    // Round-trip representative endpoints of every exponent bin.
    for(u32 e=0;e<255;++e) for(u32 frac:{0u,1u,0x400001u,0x7fffffu}) {
        const auto raw=(e<<23)|frac;
        const float x=std::bit_cast<float>(raw);
        if(detail::floor_bits(detail::widen(x))!=raw)
            throw std::runtime_error("magnitude conversion mismatch");
        for(float sign:{x,-x}) {
            trust::Window r(detail::widen(sign),0);
            if(!r.contains(sign)) throw std::runtime_error("zero-radius boundary missed");
        }
    }
    Data data(168281);
    for(auto law:{"uniform","clustered","skew","line","tiny","broad"}) {
        for(u32 n:{0,1,7,8,9,15,16,17,31,32,33,39,40,41,47,48,49,63,64,65,97,257,513,1029}) {
            auto s=data.make(n,law);
            for(int j=0;j<9;++j) verify(s.view(),data.sample(law));
            for(auto q:{Point{},Point{top,-top,small},Point{small,-small,0},Point{-top,-top,-top}})
                verify(s.view(),q);
            if(n) verify(s.view(),s.view()[n-1]);
        }
    }
    // Force reordered axes, all possible column offsets and several waves.
    for(auto law:{"uniform","broad","tiny","skew"}) {
        auto src=data.make(4400,law);
        for(u32 k=0;k<16;++k) {
            const auto offset=[&](std::span<const float> col,u32 shift) {
                return col.subspan(shift,4313+k);
            };
            View v{offset(src.x,k),offset(src.y,(k*3+1)%16),offset(src.z,(k*5+2)%16)};
            verify(v,data.sample(law));
        }
    }
    // A line can fool fixed-axis filters. The exact fallback must win
    // even after aligned peeling, compaction, and stale-wave bounds.
    for(u32 axis=0;axis<3;++axis) {
        Sites v;
        for(u32 k=0;k<4307;++k) v.push({1,0x1p-30f,0});
        v.y[4201]=0;v.y[4244]=0;
        if(axis==1) std::swap(v.x,v.y);
        if(axis==2) std::swap(v.y,v.z);
        if(verify(v.view(),{}).id!=4201) throw std::runtime_error("wrong shared-wave tie");
    }
    // Random singleton pairs force materialization of the full dyadic,
    // even when these extreme distances would never win a larger scan.
    for(int k=0;k<4096;++k) {
        const auto a=data.sample("broad");
        const auto q=data.sample("broad");
        verify({{&a.x,1},{&a.y,1},{&a.z,1}},q);
    }
    Sites sites;
    for(u32 j=0;j<99;++j) sites.push({top,-top,top});
    verify(sites.view(),{-top,top,-top});
    for(u32 j=0;j<99;++j) {
        sites.x[j]=1;sites.y[j]=small;sites.z[j]=0;
        sites.x[(j+37)%99]=-1;sites.y[(j+37)%99]=0;sites.z[(j+37)%99]=small;
        verify(sites.view(),{});
        for(u32 i:{j,(j+37)%99}) {sites.x[i]=top;sites.y[i]=-top;sites.z[i]=top;}
    }
    sites.x[0]=-0.f;sites.y[0]=0.f;sites.z[0]=-0.f;
    sites.x[1]=0.f;sites.y[1]=-0.f;sites.z[1]=0.f;
    if(verify(sites.view(),{}).id!=0) throw std::runtime_error("signed-zero tie");
    for(u32 b:{0x7f800000u,0xff800000u,0x7fc12345u,0xff800001u}) {
        const float f=std::bit_cast<float>(b);
        for(auto q:{Point{f,0,0},Point{0,f,0},Point{0,0,f}}) reject({},q);
    }
    for(auto m:methods) {
        try {(void)m.fast({sites.x,{},sites.z},{},nullptr);}
        catch(const std::invalid_argument&){continue;}
        throw std::runtime_error("accepted ragged input");
    }
    sites=data.make(97,"tiny");
    const auto q=data.sample("tiny");
    for(int mode:{FE_UPWARD,FE_DOWNWARD,FE_TOWARDZERO}) {
        if(std::fesetround(mode)!=0) throw std::runtime_error("rounding unsupported");
        verify(sites.view(),q);
    }
    if(std::fesetround(FE_TONEAREST)!=0) throw std::runtime_error("rounding restore");
#if defined(__SSE__)
    const auto old=_mm_getcsr();
    for(u32 extra:{1u<<15,1u<<6,1u<<13}) {
        _mm_setcsr(old|extra);
        verify(sites.view(),q);
    }
    _mm_setcsr(old);
#endif
    std::cout<<"ok: "<<cases<<" oracle cases per method, "<<std::size(methods)
             <<" methods, "<<isa<<", invalid queries, ragged input, ties and FP fallback\n";
}

using Clock=std::chrono::steady_clock;
auto stamp(){
    std::atomic_signal_fence(std::memory_order_seq_cst);
    const auto t=Clock::now();
    std::atomic_signal_fence(std::memory_order_seq_cst);
    return t;
}
void bench(u32 n,u32 rounds,u64 seed,std::string_view law) {
    if(!detail::filtered_environment()) throw std::runtime_error("benchmark requires default FP environment");
    Data data(seed);
    const auto storage=data.make(n,law);
    const auto p=storage.view();
    std::vector<u64> scrub((128ull<<20)/sizeof(u64),1);
    volatile u64* churn=scrub.data();
    std::vector<Method> order(std::begin(methods),std::end(methods));
    std::mt19937_64 random(seed+19);
    for(u32 rep=0;rep<rounds;++rep) {
        const auto q=data.sample(law);
        struct Sample {Hit h;std::int64_t wall,cpu;};
        std::array<Sample,std::size(methods)> samples;
        std::shuffle(order.begin(),order.end(),random);
        u32 slot=0;
        for(auto method:order) {
            for(std::size_t i=0;i<scrub.size();i+=8) churn[i]=churn[i]+1;
            const auto c=std::clock();
            const auto start=stamp();
            const auto got=method.fast(p,q,nullptr);
            const auto stop=stamp();
            const auto cpu=std::int64_t((std::clock()-c)*1e9/CLOCKS_PER_SEC);
            samples[slot++]={got,std::chrono::duration_cast<std::chrono::nanoseconds>(stop-start).count(),cpu};
        }
        // Only after all timed calls on this trial: independent exhaustive
        // validation and a separate instrumented replay for work counts.
        const auto truth=oracle::brute(p,q);
        for(slot=0;slot<order.size();++slot) {
            const auto method=order[slot];
            const auto& [got,wall,cpu]=samples[slot];
            Counts work;
            auto other=method.tracked(p,q,&work);
            if(got!=truth || other!=truth) throw std::runtime_error("timed exactness mismatch");
            std::cout<<law<<','<<n<<','<<seed<<','<<rep<<','<<slot<<','<<isa<<','<<method.name<<','
                     <<wall<<','<<cpu<<','<<work.estimates<<','<<work.ambiguous<<','<<work.dyadics<<','
                     <<work.first_axis<<','<<work.second_axis<<','<<work.second<<','<<work.third<<','
                     <<got.id<<','<<std::hex<<std::setfill('0');
            for(auto it=got.d2.word.rbegin();it!=got.d2.word.rend();++it) std::cout<<std::setw(16)<<*it;
            std::cout<<std::dec<<'\n';
        }
    }
}
} // namespace
int main(int argc,char** argv) try {
    if(argc==1) {check();return 0;}
    if(argc!=4) throw std::invalid_argument("usage: trusted32 [N rounds seed]");
    auto val=[](const char* s,u32 cap) {
        const auto v=std::stoull(s);
        if(!v || v>cap) throw std::invalid_argument("out of bounds");
        return u32(v);
    };
    u32 n=val(argv[1],1u<<29),r=val(argv[2],100000);
    std::cout<<"distribution,n,seed,trial,slot,isa,method,total_ns,cpu_ns,estimates,ambiguous,dyadics,"
                "primary_axis,secondary_axis,second,third,id,d2_hex\n";
    for(auto law:{"uniform","clustered","skew"}) bench(n,r,std::stoull(argv[3]),law);
} catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
