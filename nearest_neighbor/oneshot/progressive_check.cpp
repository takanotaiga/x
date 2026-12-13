#include "compact.hpp"
#include "data.hpp"
#include <iostream>
using namespace xnn;
namespace {
u64 checks=0;
using Points=std::vector<Point>;
void check(const Points& p,const Points& q) {
    std::vector<Hit> truth,got(q.size());
    for(auto v:q) truth.push_back(brute_force(p,v));
    for(u32 load:{1,8,24,64}) {
        stream::Compact tree(p,load);
        tree.nearest_many(q.data(),q.size(),got.data());
        if(got!=truth) throw std::runtime_error("eager batch mismatch");
        Count count;
        for(std::size_t i=0;i<q.size();++i) {
            if(tree.nearest(q[i])!=truth[i] || tree.nearest(q[i],&count)!=truth[i])
                throw std::runtime_error("eager single-query mismatch");
        }
        if(count.points>count.lanes) throw std::runtime_error("invalid counts");
    }
    for(u32 delay:{1,32,63}) {
        stream::Progressive a(p,delay),b(p,delay);
        b.nearest_many(q.data(),q.size(),got.data());
        if(got!=truth || b.indexed()!=(q.size()>delay))
            throw std::runtime_error("progressive batch mismatch");
        for(std::size_t i=0;i<q.size();++i) {
            if(a.nearest(q[i])!=truth[i] || a.indexed()!=(i>=delay) ||
               ((a.bytes()>0)!=(i>=delay && !p.empty())))
                throw std::runtime_error("promotion timing or result mismatch");
        }
    }
    checks+=q.size();
}
template<class F>
void reject(F fn) {
    try {fn();} catch(const std::out_of_range&) {return;}
    throw std::runtime_error("invalid coordinate accepted");
}
}

int main() try {
    const Points edge={{lower,lower,lower},{upper,upper,upper},{lower,upper,lower},
        {upper,lower,upper},{0,0,0},{1,0,0},{-1,0,0}};
    Points queries;
    for(int x=-5;x<=5;++x)
        for(int y=-5;y<=5;++y)
            for(int z=-5;z<=5;++z) queries.push_back({x,y,z});
    queries.insert(queries.end(),edge.begin(),edge.end());
    check({},queries);
    check(edge,queries);
    check(Points(512,Point{}),queries);
    Points sites;
    for(int x=-4;x<=4;x+=2)
        for(int y=-4;y<=4;y+=2)
            for(int z=-4;z<=4;z+=2) sites.push_back({x,y,z});
    check(sites,queries);
    // Skinny, deeply nested occupied cells, including coincident sites.
    sites.assign(127,Point{});
    for(int i=0;i<29;++i) sites.push_back({1<<i,0,0});
    check(sites,queries);
    // Late SIMD blocks may include other globally eligible sites.
    for (unsigned i=0;i<259;++i) {
        Points p(259,Point{17,34,51});
        p[i]={0,1,0}; p[(i+65)%259]={-1,0,0};
        check(p,edge);
    }
    for(unsigned seed:{937,1849,94357}) {
        stream::Data data(seed);
        for(auto law:{"uniform","clustered","skew","skew30","plane","line","needle","broad"}) {
            for(u32 n:{1,7,8,9,31,32,33,63,64,65,127,128,129,255,256,257,1023,4099}) {
                auto p=data.generate(n,law);
                auto q=data.generate(89,law);
                auto other=data.generate(32,"broad");
                q.insert(q.end(),other.begin(),other.end());
                q.insert(q.end(),edge.begin(),edge.end());
                q.push_back(p.back());
                check(p,q);
            }
        }
    }
    for(auto bad:{Point{INT32_MIN,0,0},Point{upper+1,0,0},
                  Point{0,lower-1,0},Point{0,0,INT32_MAX}}) {
        Points p(512,Point{});
        p.back()=bad;
        reject([&]{(void)stream::Compact(p);});
        reject([&]{(void)stream::Progressive(p).nearest(Point{});});
        stream::Progressive seq(edge,1);
        reject([&]{(void)seq.nearest(bad);});
        if(seq.nearest(edge[0]).id || seq.indexed()) throw std::runtime_error("failed prefix");
        reject([&]{(void)seq.nearest(bad);});
        if(seq.indexed() || seq.nearest(edge[1]).id!=1 || !seq.indexed())
            throw std::runtime_error("failed transition");
        reject([&]{(void)seq.nearest(bad);});
    }
    std::cout<<"ok: "<<checks<<" queries vs brute force, scalar and batch APIs, "
             <<"four eager loads and three promotion delays; "<<isa()<<"\n";
} catch(const std::exception& e) {
    std::cerr<<"error: "<<e.what()<<"\n";
    return 1;
}
