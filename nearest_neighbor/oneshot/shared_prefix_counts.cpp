// Independent work replay for the AVX-512 stream8 schedule, not a timer.
// The simulation itself is scalar and runs without AVX-512.
#define XNN_RAW_TYPES_ONLY
#define XNN_STREAM8
#include "one_shot.hpp"
#include "data.hpp"
#include <iostream>

using namespace xnn;
namespace {
using View=std::span<const Point>;
struct Work {
    Hit h;
    u64 exact=0,updates=0,read=0;
    void offer(Point a,Point q,u32 id) {
        h.offer(squared(a,q),id);
        ++exact;
    }
};
Work replay(View pts,Point q,u32 p,bool shared) {
    Work total;
    std::array<Hit,4> local{};
    const auto edge=[&](u32 i){return u32(u64(i)*pts.size()/p);};
    // Each site in these disjoint prefixes is evaluated once either way.
    for(u32 i=0;i<p;++i) {
        for(u32 k=edge(i);k<std::min(edge(i)+32,edge(i+1));++k) {
            const auto d=squared(pts[k],q);
            local[i].offer(d,k);
            total.h.offer(d,k);
            ++total.exact;
            ++total.read;
        }
    }
    const Hit bound=total.h; // never communicate later improvements
    for(u32 i=0;i<p;++i) {
        const auto begin=edge(i),end=edge(i+1),base=std::min(begin+32,end);
        Work shard{shared?bound:local[i]};
        auto group=[&](u32 start,u32 count) {
            const i64 old=shard.h.d2;
            const i64 r=stream::impl::floor_radius(old);
            // Retain 16 stripes. Each axis can pass in a different
            // 16-site block. For each retained stripe test ALL its sites.
            u32 x=0,y=0,z=0;
            for(u32 j=0;j<count;++j) {
                const auto a=pts[start+j];
                x|=u32(std::abs(i64(a.x)-q.x)<=r)<<(j%16);
                y|=u32(std::abs(i64(a.y)-q.y)<=r)<<(j%16);
                z|=u32(std::abs(i64(a.z)-q.z)<=r)<<(j%16);
            }
            for(auto mask=x&y&z;mask;mask&=mask-1)
                for(u32 j=std::countr_zero(mask);j<count;j+=16)
                    shard.offer(pts[start+j],q,start+j);
            shard.read+=count;
            shard.updates+=(old>shard.h.d2);
        };
        const u32 len=((end-base)/512)*64;
        for(u32 off=0;off<len;off+=64)
            for(u32 lane=0;lane<8;++lane)
                group(base+off+lane*len,64);
        u32 k=base+8*len;
        for(;k+16<=end;k+=16) group(k,16);
        for(;k<end;++k) {
            shard.offer(pts[k],q,k);
            ++shard.read;
        }
#if defined(__AVX512F__)
        if(!shared) {
            // Cross-check the local schedule against the published kernel.
            stream::Stats measured;
            auto got=stream::impl::window<true,4,128,false,8>(
                pts.subspan(begin,end-begin),q,&measured);
            if(got.id!=none) got.id+=begin;
            if(got!=shard.h || measured.exact!=shard.exact+base-begin ||
               measured.updates!=shard.updates || measured.read!=end-begin)
                throw std::runtime_error("scalar replay differs from stream8");
        }
#endif
        total.h.offer(shard.h.d2,shard.h.id);
        total.exact+=shard.exact;
        total.updates+=shard.updates;
        total.read+=shard.read;
    }
    return total;
}
} // namespace
int main() try {
    std::cout<<"distribution,n,seed,trial,threads,local,shared,updates_local,updates_shared,d2,id\n";
    for(u32 n:{262144,1000003}) for(u32 seed:{678983,924181,415843})
    for(auto law:{"uniform","clustered","skew"}) {
        stream::Data gen(seed);
        const auto pts=gen.generate(n,law);
        for(u32 rep=0;rep<7;++rep) {
            const Point q=gen.sample(law);
            const auto truth=brute_force(pts,q); // also validate all input
            for(u32 p:{2,4}) {
                const auto a=replay(pts,q,p,false),b=replay(pts,q,p,true);
                if(a.h!=truth || b.h!=truth || a.exact<b.exact ||
                   a.updates<b.updates || a.read!=n || b.read!=n)
                    throw std::runtime_error("answer or monotonicity mismatch");
                std::cout<<law<<','<<n<<','<<seed<<','<<rep<<','<<p<<','<<a.exact<<','
                         <<b.exact<<','<<a.updates<<','<<b.updates<<','<<truth.d2<<','<<truth.id<<'\n';
            }
        }
    }
} catch(const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
