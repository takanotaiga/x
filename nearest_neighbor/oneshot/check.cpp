#include "one_shot.hpp"
#include "raw_scan.hpp"
#include "raw_pairs.hpp"
#include "box_tree.hpp"
#include "data.hpp"
#include <iostream>
#include <string>
using namespace xnn;
namespace {
u64 checks=0;
void compare(const std::vector<Point>& p,const std::vector<Point>& queries) {
    stream::BoxTree a(p,1),b(p,64);
    for(auto q:queries) {
        const auto truth=brute_force(p,q);
        stream::Stats s;
        if(stream::nearest(p,q)!=truth || stream::nearest(p,q,&s)!=truth ||
           raw::full(p,q)!=truth || raw::scan<true>(p,q)!=truth ||
#if defined(__AVX2__) && !defined(__AVX512F__)
           raw::pairs<false>(p,q)!=truth || raw::pairs<true>(p,q)!=truth ||
#endif
           a.nearest(q)!=truth || b.nearest(q)!=truth ||
           s.read!=p.size() || s.exact>p.size())
            throw std::runtime_error("wrong distance, ID or count at check "+std::to_string(checks));
#if defined(XNN_SCAN_SWEEP) && defined(__AVX512F__)
        auto verify=[&]<u32 G,u32 A,bool M>() {
            stream::Stats count;
            if(stream::impl::window<true,G,A,M>(p,q,&count)!=truth ||
               stream::impl::window<false,G,A,M>(p,q,nullptr)!=truth ||
               count.read!=p.size() || count.exact>p.size())
                throw std::runtime_error("sweep schedule mismatch");
        };
        verify.operator()<3,512,false>();
        verify.operator()<4,512,false>();
        verify.operator()<4,1024,false>();
        verify.operator()<3,512,true>();
        verify.operator()<4,256,true>();
        verify.operator()<4,512,true>();
        verify.operator()<4,1024,true>();
        if(raw::scan<true,512>(p,q)!=truth || raw::scan<true,1024>(p,q)!=truth)
            throw std::runtime_error("raw prefetch mismatch");
#endif
        ++checks;
    }
}
template<class F>
void must_reject(F run) {
    try {(void)run();} catch(const std::out_of_range&) { return; }
    throw std::runtime_error("expected invalid input rejection");
}
}

int main() try {
    const std::vector<Point> edge={{lower,lower,lower},{upper,upper,upper},
        {lower,upper,lower},{upper,lower,upper},{0,0,0},{1,0,0},{-1,0,0}};
    compare({},edge); compare(edge,edge);
    compare(std::vector<Point>(10000,Point{-13,0,7}),edge);
    // Every ordinal, including XYZ triples crossing vector boundaries,
    // can be the unique winner or the first of an exact cross-stripe tie.
    for (u32 k=0;k<259;++k) {
        std::vector<Point> p(259,{15,8,-5});
        p[k]={1,-1,0};
        compare(p,{{0,0,0},p[k]});
        p[(k+17)%p.size()]={0,1,1};
        compare(p,{{0,0,0}});
    }
    // Maximal cancellation and squared distances near the precision
    // boundary of the double sqrt used only as an integer-root hint.
    for(auto r:{0LL,1LL,37LL,(1LL<<26)-1,(1LL<<29),(1LL<<30)-1}) {
        for(auto delta:{-1,0,1}) {
            const i64 n=square(r)+delta;
            if(n<0) continue;
            const i64 s=stream::impl::floor_radius(n);
            if(square(s)>n || square(s+1)<=n) throw std::runtime_error("integer root");
        }
    }
    // Deliberately adversarial order and ties about the query origin.
    std::vector<Point> line;
    for(int i=4096;i;--i) {line.push_back({i,0,0});line.push_back({-i,0,0});}
    compare(line,edge);
    std::vector<Point> lattice;
    for(int i=-4;i<=4;++i)for(int j=-4;j<=4;++j)for(int k=-4;k<=4;++k)
        lattice.push_back({2*i,2*j,2*k});
    std::vector<Point> query;
    for(int i=-9;i<=9;++i)for(int j=-9;j<=9;++j)for(int k=-9;k<=9;++k)
        query.push_back({i,j,k});
    compare(lattice,query);
    for(unsigned seed:{17,937,3541}) {
        stream::Data data(seed);
        for(auto law:{"uniform","clustered","skew","skew30","plane","line","needle","broad"}) {
            for(u32 n:{1,7,8,9,15,16,17,31,32,33,47,48,49,63,64,65,95,96,97,
                       127,128,129,191,192,193,255,256,257,511,512,513,4099}) {
                auto sites=data.generate(n,law);
                auto queries=data.generate(80,law);
                queries.insert(queries.end(),edge.begin(),edge.end());
                queries.push_back(sites.back());
                compare(sites,queries);
                if(n>31) {
                    const auto span=std::span<const Point>(sites).subspan(1);
                    std::vector<Point> sub(span.begin(),span.end());
                    for(auto q:edge) {
                        if(stream::nearest(span,q)!=brute_force(sub,q))
                            throw std::runtime_error("unaligned span");
                        ++checks;
                    }
                }
            }
        }
    }
    // A distance-zero seed must NOT hide invalid later coordinates.
    for(u32 k=0;k<179;++k) {
        std::vector<Point> p(179,Point{});
        for(const auto bad:{Point{lower-1,0,0},Point{0,upper+1,0},
                            Point{0,0,INT32_MIN},Point{INT32_MAX,0,0}}) {
            p[k]=bad;
            must_reject([&]{return stream::nearest(p,Point{});});
            must_reject([&]{return raw::full(p,Point{});});
            must_reject([&]{return raw::scan<true>(p,Point{});});
#if defined(__AVX2__) && !defined(__AVX512F__)
            must_reject([&]{return raw::pairs<false>(p,Point{});});
            must_reject([&]{return raw::pairs<true>(p,Point{});});
#endif
        }
    }
    must_reject([&]{return stream::nearest(edge,{0,0,upper+1});});
    must_reject([&]{return raw::full(edge,{0,0,upper+1});});
    std::cout<<"ok: "<<checks<<" raw queries vs brute force, tie and rejection tests; "<<isa()<<"\n";
} catch(const std::exception& e) {
    std::cerr<<"error: "<<e.what()<<"\n";
    return 1;
}
