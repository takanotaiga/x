// No clocks, data files or dispatch changes. Synthetic work + exact differential.
#include "qmask_guard.hpp"
#include "qmask_controls.hpp"
#include "qmask_cases.hpp"
#include <iostream>
#include <string_view>

namespace {
using namespace xnn;
using namespace xnn::micro;
using namespace xnn::micro::guard;
using Data=std::vector<Point>;
constexpr Point near={1,0,0},far={upper,upper,upper};
u64 cases=0,prefixes=0,rejections=0,short_triggers=0;
unsigned alignments=0;
void check(bool ok,const char* msg) { if(!ok) throw std::runtime_error(msg); }
u32 aligned(u32 n) { return 32+64*((n-32+63)/64); }

// Independent charge replay. Unlike the optimized path this explicitly
// subtracts each packet's length, even when no query bit survives.
void replay(Sites p,const Request& q,const Trace& tr,const Batch& expected) {
    const auto n=u32(p.size());
    u32 i=std::min(n,512u);
    Batch h=control::oracle(p.first(i),q);
    micro::impl::Map map;
    u64 a=0,b=0,active=0;
    i64 balance=0,peak=0;
    u32 fired=none;
    for(;i<n;) {
        if(i==512 || i==8192 || i==65536) { map.build(q,h); ++b; }
        const u32 end=std::min(n,i+16);
        u32 k=0;
        for(u32 j=i;j<end;++j) {
            const auto m=map.lookup(p[j]);
            for(u32 lane=0;lane<q.size();++lane) if(m&(1u<<lane)) {
                ++k;
                h[lane].offer(squared(p[j],q[lane]),j);
            }
        }
        active+=k>0;
        a+=k;
        balance=std::max<i64>(0,balance-(end-i))+k;
        i=end;
        if(fired==none) {
            peak=std::max(peak,balance);
            if(balance>1024) fired=end;
        }
        check(a<=u64(i-512)+2048,"prefix work cap");
        if(fired!=none && (i-32)%64==0) break;
    }
    check(tr.pairs==a && tr.nonempty==active && tr.builds==b && tr.max_debt==peak &&
          tr.trigger==fired && tr.seed+tr.screened==i,"debt replay");
    if(fired!=none) {
        if(fired%16) { ++short_triggers; check(fired==n,"early short packet"); }
        else alignments|=1u<<((fired/16)%4);
    }
    if(i==n) {
        check(tr.transfer==none && h==expected,"terminal transfer");
    } else {
        ++prefixes;
        check(fired!=none && i==tr.transfer && i==aligned(fired) &&
              i-fired<=48 && h==tr.prefix,"handoff boundary");
        const auto pre=p.first(i);
        Trace clean,part;
        const auto truth=control::oracle(pre,q);
        check(truth==h && dense_safe(pre,q,&part)==truth &&
              control::tiled<4>(pre,q)==truth,"prefix ID/distance");
        check(dense_safe(p,q,&clean)==expected,"clean scan");
        check(tr.grouped+part.grouped==clean.grouped && tr.tail==clean.tail &&
              tr.stripes+part.stripes==clean.stripes &&
              tr.wide_groups+part.wide_groups==clean.wide_groups &&
              tr.wide_stripes+part.wide_stripes==clean.wide_stripes &&
              tr.vector_exact()+part.vector_exact()==clean.vector_exact() &&
              tr.sparse_exact()+part.sparse_exact()==clean.sparse_exact(),"suffix work equivalence");
        check(part.tiles+tr.tiles==clean.tiles+u64((i-32)%2048!=0 && tr.grouped>0),
              "one partial-tile reentry");
    }
}

Trace verify(Sites p,const Request& q,std::string_view law={}) {
    const auto oracle=control::oracle(p,q);
    Trace tr,s;
    Work vanilla,old;
    check(failover(p,q,&tr)==oracle && failover(p,q)==oracle,"hybrid answer");
    check(dense_safe(p,q,&s)==oracle && dense_safe(p,q)==oracle,"dense answer");
    check(qmask(p,q,&vanilla)==oracle && control::tiled<4,true>(p,q,&old)==oracle,"old controls");
    for(auto w:{&tr,&s}) {
        check(w->admitted==p.size() && w->seed+w->screened+w->grouped+w->tail==p.size(),
              "admission partition");
        check(w->grouped%64==0 && w->tail<64 && w->builds<=3 &&
              w->pairs<=w->screened+2048 && w->max_debt<=1280 &&
              w->scalar_exact()+w->vector_exact()<=u64(p.size())*16,"work bound");
        check(w->wide_stripes>=3*w->wide_groups && w->wide_stripes<=16*w->wide_groups &&
              w->wide_stripes<=w->stripes && w->vector_exact()-4*w->wide_stripes<=52*w->wide_groups,
              "wide lane bound");
    }
    check(tr.seed==std::min<std::size_t>(p.size(),512) &&
          s.seed==std::min<std::size_t>(p.size(),32),"seed");
    check(16*(s.seed+s.tail)+4*s.stripes==old.exact,"unmodified tile count");
    check(tr.scalar_exact()<=s.scalar_exact()+8192+tr.screened+2048,"extra scalar budget");
    check(tr.vector_exact()<=s.vector_exact(),"extra vector budget");
    if(tr.transfer==none) check(tr.scalar_exact()==vanilla.exact &&
                                vanilla.lookups==3*tr.screened,"unswitched work");
    replay(p,q,tr,oracle);
    if(!law.empty()) {
        std::cout<<law<<','<<p.size()<<','<<vanilla.exact<<','<<old.exact<<','
                 <<s.scalar_exact()<<','<<s.vector_exact()<<','<<tr.admitted<<','
                 <<tr.seed<<','<<tr.screened<<','<<tr.pairs<<','<<tr.builds<<','
                 <<tr.max_debt<<','<<tr.nonempty<<','<<(tr.trigger==none?-1:i64(tr.trigger))<<','
                 <<(tr.transfer==none?-1:i64(tr.transfer))<<','<<tr.grouped<<','<<tr.tail<<','
                 <<tr.wide_groups<<','<<tr.scalar_exact()<<','<<tr.vector_exact()<<'\n';
    }
    ++cases;
    return tr;
}

Data burst(u32 n,u32 start) {
    Data p(n,far);
    std::fill_n(p.begin(),std::min(n,512u),near);
    for(u32 i=start;i<std::min(n,start+80);++i) p[i]=near;
    return p;
}
void boundaries() {
    Request q{};
    for(u32 phase:{0,16,32,48}) {
        const u32 start=512+phase;
        const u32 fired=start+80,at=aligned(fired);
        // Check exact handoff, every shorter tail, and a fully empty run
        // immediately after debt before the first full sparse group.
        for(u32 n=fired-16;n<=at+65;++n) {
            auto p=burst(n,start);
            if(n>at) p.back()={};
            const auto a=verify(p,q);
            if(n>=fired) check(a.trigger==fired,"forced alignment");
            if(n>at) check(a.transfer==at,"forced transfer");
        }
        for(u32 extra:{127,128,129,2047,2048,2049,4097}) {
            auto p=burst(at+extra,start);
            p[at+13]=p.back()={};
            const auto a=verify(p,q);
            check(a.transfer==at && a.sparse_exact()>0,"first sparse group");
        }
    }
    // Right before and across a tile endpoint or a scheduled map refresh.
    for(u32 fired:{2064,2080,2096,8176,8192,8208,8224,65520,65536,65552,65568}) {
        const auto at=aligned(fired);
        auto p=burst(at+2129,fired-80);
        p[at+100]=p.back()={};
        const auto a=verify(p,q);
        check(a.trigger==fired && a.transfer==at,"refresh crossing");
    }
    // 4 full packets -> 976 debt. Four live sites add 64, minus 16
    // credit = exactly 1024, not a trigger. The empty packet gives credit.
    auto p=burst(800,512);
    std::fill(p.begin()+580,p.begin()+592,far);
    auto a=verify(p,q);
    check(a.trigger==none && a.max_debt==1024,"strict threshold");
    std::fill_n(p.begin()+608,16,near);
    a=verify(p,q);
    check(a.trigger==624 && a.transfer==672,"debt after sparse packet");
    // A short final packet can fire but has nothing left to transfer.
    auto t=verify(burst(580,512),q);
    check(t.trigger==580 && t.transfer==none,"short terminal threshold");
    // Long runs with one live site per packet cost exactly 16 per packet.
    p.assign(9301,far);
    std::fill_n(p.begin(),512,near);
    for(u32 i=512;i+16<=p.size();i+=16) p[i]=near;
    a=verify(p,q);
    check(a.trigger==none && a.max_debt==16,"sustained allowance");
}
void lanes() {
    Request q{};
    // The first switched group begins at global ID 608. Make k stripes
    // live and force a tie whose earlier site is in a later stripe.
    for(u32 k=0;k<=16;++k) {
        auto p=burst(672,512);
        for(u32 i=0;i<k;++i) p[608+i]=near;
        if(k>=2) p[609]=p[624]={};
        const auto a=verify(p,q);
        check(a.transfer==608 && a.stripes==k*16 &&
              a.wide_groups==(k>=3?16u:0u),"stripe split");
    }
    for(u32 k=0;k<64;++k) {
        auto p=burst(736,512);
        std::fill(p.begin()+608,p.end(),near);
        p[608+k]=p[672+k]={};
        auto a=verify(p,q);
        check(a.transfer==608 && a.wide_groups>=16,"wide packet lane");
    }
    Data p(8241,far);
    q.fill({lower,lower,lower});
    verify(p,q); // full domain differences, large tied distances
    p[670]=p[677]=q[0];
    verify(p,q);
}
void reject(const Data& p,const Request& q) {
    auto test=[](auto fn) {
        try { fn(); }
        catch(const std::out_of_range&) { ++rejections; return; }
        throw std::logic_error("bad input accepted");
    };
    Trace tr;
    test([&]{control::oracle(p,q);});
    test([&]{failover(p,q);});
    test([&]{failover(p,q,&tr);});
    test([&]{dense_safe(p,q);});
    test([&]{dense_safe(p,q,&tr);});
}
void malformed() {
    Request q{};
    Data p(2241,Point{});
    u32 next=0;
    auto bad=[&] {
        const i32 values[]={INT32_MAX,upper+1,INT32_MIN,lower-1};
        const auto v=values[next%4];
        const auto axis=next++%3;
        return Point{axis==0?v:0,axis==1?v:0,axis==2?v:0};
    };
    for(auto& a:q) { a=bad(); reject({},q); reject(p,q); a={}; }
    for(u32 i:{0,1,31,32,511,512,527,528,575,576,591,592,607,608,609,671,672,
               2079,2080,2207,2208,2240}) {
        p[i]=bad(); reject(p,q); p[i]={};
    }
    for(u32 pos:{512,576,592,608,2064,2080}) for(u32 j=0;j<16;++j) {
        p[pos+j]=bad(); reject(p,q); p[pos+j]={};
    }
    for(u32 n:{513,577,593,607,609,671,673,8192,8193,8208,65536,65537,65552,65555}) {
        // Invalid final point after an exact zero, with and without handoff.
        Data a(n,far); a[0]={}; a.back()=bad(); reject(a,q);
        Data b(n,Point{}); b.back()=bad(); reject(b,q);
    }
}

void synthetic() {
    stream::Data d(2071151);
    Request q{};
    for(u32 n:{0,1,15,16,17,31,32,33,95,96,97,511,512,513,527,528,529,2064,2080,
               2081,8192,8193,65536,65537}) {
        auto p=d.generate(n,"broad");
        for(auto& a:q) a=d.sample("skew30");
        verify(p,q);
    }
    for(int i=0;i<48;++i) {
        auto p=d.generate(700+d.rng()%4200,"uniform");
        for(auto& a:q) a=d.sample("uniform");
        std::fill_n(p.begin(),(i%2)?640:512,far);
        verify(p,q);
    }
    std::cout<<"law,n,qmask_exact,tile4_exact,dense_scalar,dense_vector,admitted,seed,screened,"
                "map_pairs,maps,max_debt,nonempty,trigger,transfer,grouped,tail,wide_groups,"
                "guard_scalar,guard_vector\n";
    for(auto law:{"uniform","clustered","skew","off","ties","late"}) {
        // Same fixtures as the prior untimed work test, not timed seeds.
        const auto f=generate(131089,law,3866117);
        verify(f.p,f.q,law);
    }
    auto p=burst(8193,512);
    std::fill_n(p.begin()+1024,4096,far);
    q.fill({});
    verify(p,q,"brief-burst");
}
} // namespace
int main() try {
    boundaries(); lanes(); malformed(); synthetic();
    check(alignments==15 && short_triggers>0,"trigger coverage");
    std::cerr<<"PASS cases="<<cases<<" prefix checks="<<prefixes
             <<" invalid rejections="<<rejections<<" short triggers="<<short_triggers
             <<" alignments=4/4\n";
} catch(const std::exception& e) {
    std::cerr<<"FAIL: "<<e.what()<<'\n';
    return 1;
}
