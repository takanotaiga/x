// One pinned real-shape protocol. Invoke via measured32.py except for
// --self-test. Raw inputs and individual answers are never emitted.
#include "measured32_digest.hpp"
#include "binary32_oracle.hpp"
#include "trusted32_controls.hpp"
#include <atomic>
#include <chrono>
#include <ctime>
#include <iostream>
#include <numeric>
#if !defined(__AVX2__)
#error "This comparison requires an AVX2 or AVX-512 host"
#endif

namespace measured {
using trusted::Counts;
namespace trust=trusted::impl;
namespace unchecked=trusted::controls;
template<auto Fast,auto Counted> Hit invoke(View p,Point q,Counts* s) {
    return s?Counted(p,q,s):Fast(p,q,nullptr);
}
struct Method {
    const char *contract,*name;
    Hit (*call)(View,Point,Counts*);
};
constexpr Method methods[]={
    {"checked","gate",invoke<detail::search<false>,detail::search<true>>},
    {"checked","full",invoke<controls::branch<false,false>,controls::branch<true,false>>},
    {"checked","partial",invoke<controls::branch<false,true>,controls::branch<true,true>>},
    {"checked","simd",invoke<controls::simd<false,0>,controls::simd<true,0>>},
    {"checked","simd512",invoke<controls::simd<false,512>,controls::simd<true,512>>},
    {"checked","simd2048",invoke<controls::simd<false,2048>,controls::simd<true,2048>>},
    {"checked","cube",invoke<controls::cube<false,0>,controls::cube<true,0>>},
    {"checked","cube512",invoke<controls::cube<false,512>,controls::cube<true,512>>},
    {"checked","cube2048",invoke<controls::cube<false,2048>,controls::cube<true,2048>>},
    {"checked","gate0",invoke<detail::search<false,0>,detail::search<true,0>>},
    {"checked","gate2048",invoke<detail::search<false,2048>,detail::search<true,2048>>},
    {"trusted","rivet",invoke<trust::scan<false>,trust::scan<true>>},
    {"trusted","full",invoke<unchecked::branch<false,false>,unchecked::branch<true,false>>},
    {"trusted","partial",invoke<unchecked::branch<false,true>,unchecked::branch<true,true>>},
    {"trusted","simd",invoke<unchecked::simd<false,0>,unchecked::simd<true,0>>},
    {"trusted","simd512",invoke<unchecked::simd<false,512>,unchecked::simd<true,512>>},
    {"trusted","simd2048",invoke<unchecked::simd<false,2048>,unchecked::simd<true,2048>>},
    {"trusted","cube",invoke<unchecked::cube<false,0>,unchecked::cube<true,0>>},
    {"trusted","cube512",invoke<unchecked::cube<false,512>,unchecked::cube<true,512>>},
    {"trusted","cube2048",invoke<unchecked::cube<false,2048>,unchecked::cube<true,2048>>},
    {"trusted","slab",invoke<trust::scan<false,false,1,0,true>,trust::scan<true,false,1,0,true>>},
    {"trusted","slab2048",invoke<trust::scan<false,false,1,2048,true>,trust::scan<true,false,1,2048,true>>},
    {"trusted","two",invoke<trust::scan<false,false,1>,trust::scan<true,false,1>>},
    {"trusted","adaptive",invoke<trust::scan<false,true,1>,trust::scan<true,true,1>>},
    {"trusted","fixed",invoke<trust::scan<false,false>,trust::scan<true,false>>},
    {"trusted","branched",invoke<trust::scan<false,true,128,2048,false,false>,trust::scan<true,true,128,2048,false,false>>},
};
constexpr u32 total=std::size(methods);
static_assert(total==26);
using Clock=std::chrono::steady_clock;
using Time=Clock::time_point;
Time stamp() {
    std::atomic_signal_fence(std::memory_order_seq_cst);
    auto t=Clock::now();
    std::atomic_signal_fence(std::memory_order_seq_cst);
    return t;
}
u64 ns(Time a,Time b) {return std::chrono::duration_cast<std::chrono::nanoseconds>(b-a).count();}
void self_test() {
    if(sha256("abc")!="ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad" ||
       sha256(std::string(1000000,'a'))!="cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0")
        fail("SHA-256 self-test");
    std::string ch,qh;
    for(auto fmt:{"ascii","binary_little_endian","binary_big_endian"}) {
        std::string bytes="ply\nformat "+std::string(fmt)+" 1.0\ncomment synthetic\n"
            "element vertex 30040\nproperty float x\nproperty uchar red\n"
            "property double y\nproperty float z\nelement face 0\n"
            "property list uchar int vertex_indices\nend_header\n";
        const auto data_start=bytes.size();
        const bool ascii=std::string_view(fmt)=="ascii";
        auto emit=[&](u64 bits,int size) {
            for(int i=0;i<size;++i) bytes.push_back(char(bits>>(8*(fmt[7]=='l'?i:size-i-1))));
        };
        for(u32 i=0;i<30040;++i) {
            auto x=i==0?1:i,y=x%41,z=x%83;
            if(ascii) bytes+=std::to_string(x)+" 17 "+std::to_string(y)+" "+std::to_string(z)+"\n";
            else {
                emit(std::bit_cast<u32>(float(x)),4);
                emit(17,1);
                emit(std::bit_cast<u64>(double(y)),8);
                emit(std::bit_cast<u32>(float(z)),4);
            }
        }
        auto c=Reader(bytes).decode();
        if(c.width!=std::array<unsigned,3>{32,64,32}) fail("bad precision metadata");
        auto s=split(c.pts);
        if(s.retained.size()!=30019 || s.source_id[0]!=0 || s.source_id[1]!=1)
            fail("duplicate handling");
        Columns cols(s.retained);
        auto h1=column_hash(cols.view()),h2=query_hash(s);
        if(!ch.empty() && (ch!=h1 || qh!=h2)) fail("serialization disagreement");
        ch=h1;qh=h2;
        auto must_fail=[](const std::string& body) {
            try {(void)Reader(body).decode();}
            catch(const std::runtime_error&){return;}
            fail("malformed file accepted");
        };
        must_fail(bytes.substr(0,bytes.size()-(ascii?8:2)));
        must_fail(bytes+"?");
        if(ascii) bytes.replace(data_start,1,"nan");
        else {
            const u32 inf=0x7f800000;
            for(int j=0;j<4;++j) bytes[data_start+j]=char(inf>>(8*(fmt[7]=='l'?j:3-j)));
        }
        must_fail(bytes);
    }
    std::cout<<"ok: synthetic PLY, SHA-256, deterministic queries and stable split; no search\n";
}
struct Results {
    std::array<u64,7> wall{},cpu{};
    u64 estimates=0,ambiguous=0,dyadics=0,second=0,third=0;
};
u64 mid(std::array<u64,7> x) {
    std::sort(x.begin(),x.end());
    return x[3];
}
void report(std::ostream& out,const std::array<Results,total>& r,u32 group) {
    const char* families[]={"heldout","box","exterior"};
    for(u32 k=0;k<total;++k) {
        const auto& row=r[k];
        out<<families[group/3]<<','<<seeds[group%3]<<','<<methods[k].contract<<','
           <<methods[k].name<<','<<mid(row.wall)<<','<<mid(row.cpu)<<','
           <<row.estimates<<','<<row.ambiguous<<','<<row.dyadics<<',';
        if(k>=11) out<<row.second<<','<<row.third;
        else out<<',';
        out<<',';
        if(k==0 || k==11) {
            auto wins=[&](u32 n) {
                u32 count=0;
                for(u32 i=0;i<7;++i) {
                    bool win=true;
                    for(u32 j=1;j<=n;++j) win&=row.wall[i]<r[k+j].wall[i];
                    count+=win;
                }
                return count;
            };
            out<<wins(k?12:8)<<','<<wins(k?14:10);
        } else out<<',';
        out<<'\n';
    }
}
void record(View sites,const Split& s) {
    std::ostringstream aggregate;
    aggregate<<"family,seed,contract,method,median_ns,median_cpu_ns,estimates,ambiguous,dyadics,"
               "second,third,wins_direct,wins_all\n";
    std::mt19937_64 rng(570041);
    std::vector<u64> conditioning((128ull<<20)/sizeof(u64),1);
    volatile u64* memory=conditioning.data();
    for(u32 g=0;g<9;++g) {
        std::array<Results,total> rows{};
        for(u32 trial=0;trial<7;++trial) {
            const auto q=s.query[g*7+trial];
            std::array<Hit,total> hits;
            std::array<u32,total> order;
            std::iota(order.begin(),order.end(),0u);
            for(u32 i=total;i>1;--i) std::swap(order[i-1],order[bounded(rng,i)]);
            for(auto k:order) {
                for(std::size_t j=0;j<conditioning.size();j+=8) memory[j]=memory[j]+1;
                const auto cpu=std::clock();
                const auto before=stamp();
                const auto answer=methods[k].call(sites,q,nullptr);
                const auto after=stamp();
                rows[k].cpu[trial]=u64((std::clock()-cpu)*1e9/CLOCKS_PER_SEC);
                rows[k].wall[trial]=ns(before,after);
                hits[k]=answer;
            }
            const auto truth=oracle::brute(sites,q);
            if(truth.id>=s.source_id.size() || truth.d2==Distance{}) fail("invalid holdout result");
            const auto source=s.source_id[truth.id];
            for(u32 k=0;k<total;++k) {
                Counts c;
                if(hits[k]!=truth || s.source_id[hits[k].id]!=source ||
                   methods[k].call(sites,q,&c)!=truth) fail("exact comparison failed");
                auto& row=rows[k];
                row.estimates+=c.estimates;row.ambiguous+=c.ambiguous;
                row.dyadics+=c.dyadics;row.second+=c.second;row.third+=c.third;
            }
        }
        report(aggregate,rows,g);
    }
    std::cout<<aggregate.str();
}
} // namespace measured
int main(int argc,char** argv) try {
    using namespace measured;
    if(argc==2 && std::string_view(argv[1])=="--self-test") {self_test();return 0;}
    const bool timed=argc==6 && std::string_view(argv[1])=="--record";
    if(!timed && !(argc==4 && std::string_view(argv[1])=="--inspect"))
        fail("use measured32.py with verified input");
    const u32 size=integer(argv[2]);
    if(!size || size>10*1024*1024) fail("source size cap");
    std::string raw(size,0);
    if(!std::cin.read(raw.data(),size) || std::cin.peek()!=EOF || sha256(raw)!=argv[3])
        fail("source SHA mismatch");
    const auto t0=stamp();
    const auto source=Reader(raw).decode();
    const auto t1=stamp();
    const auto s=split(source.pts);
    const auto t2=stamp();
    const Columns cols(s.retained);
    const auto t3=stamp();
    auto ch=column_hash(cols.view()),qh=query_hash(s);
    if(timed && (ch!=argv[4] || qh!=argv[5])) fail("canonical input hash mismatch");
#if defined(__AVX512F__)
    std::cout<<"isa AVX512\n";
#else
    std::cout<<"isa AVX2\n";
#endif
    std::cout<<"format "<<source.format<<"\nxyz_bits "<<source.width[0]<<'/'<<source.width[1]<<'/'
             <<source.width[2]<<"\nrows "<<source.pts.size()<<"\nsites "<<s.retained.size()
             <<"\ncolumns_sha256 "<<ch<<"\nqueries_sha256 "<<qh
             <<"\ndecode_ns "<<ns(t0,t1)<<"\nsplit_ns "<<ns(t1,t2)
             <<"\ncolumns_ns "<<ns(t2,t3)<<"\n\n";
    if(timed) record(cols.view(),s);
} catch(const std::exception& e) {std::cerr<<"error: "<<e.what()<<'\n';return 1;}
