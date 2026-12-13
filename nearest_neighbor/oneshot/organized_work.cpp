// Untimed synthetic correctness and work-count diagnostic.
#include "organized.hpp"
#include "one_shot.hpp"
#include "raw_scan.hpp"
#include "box_tree.hpp"
#include <iostream>
#include <numeric>
#include <random>
#include <string_view>
namespace {
using namespace xnn;
using namespace xnn::organized;
using Data=std::vector<Point>;
void require(bool ok,const char* why) {if(!ok) throw std::runtime_error(why);}

// Independent unsigned-128 exhaustive arithmetic, no shared distance helper.
Hit reference(const Data& p,Point q) {
    using U=__uint128_t;
    auto sq=[](i32 x,i32 y) {
        const u64 d=x>y?u64(i64(x)-y):u64(i64(y)-x);
        return U(d)*d;
    };
    auto best=~U(0);
    u32 id=none;
    for(u32 i=0;i<p.size();++i) if(p[i].z) {
        auto a=p[i];
        const auto d=sq(a.x,q.x)+sq(a.y,q.y)+sq(a.z,q.z);
        if(d<best) {best=d;id=i;}
    }
    if(id==none) return {};
    require(best<=U(std::numeric_limits<i64>::max()),"overflow oracle");
    return {i64(best),id};
}
i32 rounded(i64 x,i64 f){return i32((x+(x>=0?f/2:-f/2))/f);}
Point project(i32 x,i32 y,i32 z,Camera c) {
    return {rounded(i64(x-c.cx)*z,c.f),rounded(i64(y-c.cy)*z,c.f),z};
}
struct Draw {
    std::mt19937_64 rng;
    explicit Draw(u64 s):rng(s) {}
    u32 next(u32 n){return u32((__uint128_t(rng())*n)>>64);}
    i32 depth(bool skew) {
        u64 v=next(65536);
        if(skew) {v=(v*v)>>16;v=(v*v)>>16;}
        return 4096+i32(v>>4);
    }
};
template<Rule R>
void verify(const Data& p,Point q,Camera c,Hit truth) {
    Counts stats;
    auto got=nearest_checked<R>(p,q,c,&stats);
    require(got==truth && nearest_trusted<R>(p,q,c)==truth,"structured result mismatch");
    require(stats.records<=p.size()+1 && stats.audited==p.size() &&
            stats.distances<=stats.records,"work accounting mismatch");
}
u32 tests=0;
void check_frame(const Data& p,Point q,Camera c) {
    const auto truth=reference(p,q);
    verify<Rule::window>(p,q,c,truth);
    verify<Rule::rings>(p,q,c,truth);
    verify<Rule::planes>(p,q,c,truth);
    verify<Rule::dual>(p,q,c,truth);
    verify<Rule::joint>(p,q,c,truth);
    ++tests;
}
void reject(const Data& p,Point q,Camera c) {
    try {(void)nearest_checked(p,q,c);}
    catch(const std::invalid_argument&){return;}
    catch(const std::out_of_range&){return;}
    throw std::runtime_error("invalid frame accepted");
}
void correctness() {
    Draw gen(1573319);
    for(i32 w:{1,2,3,4,5,9,16,17,38,61}) for(i32 h:{1,3,8,15,28}) {
        for(int mode=0;mode<4;++mode) {
            const i32 f=mode==0?1:mode==1?std::max(w,h):16384;
            Camera c{w,h,f,i32(gen.next(w)),i32(gen.next(h)),f/2,1,8192};
            Data p(w*h);
            for(i32 y=0;y<h;++y) for(i32 x=0;x<w;++x) {
                if(mode==3 || (mode==1 && gen.next(3))) continue;
                p[y*w+x]=project(x,y,1+i32(gen.next(8192)),c);
            }
            for(auto q:{Point{lower,lower,lower},Point{upper,upper,upper},
                        Point{upper,lower,1},Point{0,0,0},Point{0,0,-4096},Point{0,0,8192},
                        p.front(),p.back()}) check_frame(p,q,c);
            for(int j=0;j<17;++j) {
                const auto x=i32(gen.next(3*w))-w,y=i32(gen.next(3*h))-h;
                const auto z=i32(gen.next(18000))-2000;
                check_frame(p,project(x,y,z,c),c);
            }
        }
    }
    // Oldest equal hit must survive a later projected seed. Tiny depth
    // and large focal length yield many identical quantized positions.
    Camera c{41,39,16384,20,19,8192,1,upper};
    Data p(c.width*c.height,Point{0,0,1});
    check_frame(p,{0,0,1},c);
    require(nearest_trusted(p,{0,0,1},c).id==0,"equal seed cutoff");
    p.front()={};p.back()={};
    check_frame(p,{0,0,1},c);
    // A lying producer can place the true winner off its advertised ray.
    // The trusted result is UNSPECIFIED here; only checked must reject.
    Data liar=p;liar.back()={0,0,32768};reject(liar,{0,0,1},c);
    liar=p;liar[0]={0,1,0};reject(liar,{},c);
    liar=p;liar[0]={0,0,-1};reject(liar,{},c);
    liar=p;liar[0]={upper+1,0,1};reject(liar,{},c);
    reject(p,{lower-1,0,0},c);
    auto invalid=c;invalid.cx=c.width;reject(p,{},invalid);
    invalid=c;invalid.f=0;reject(p,{},invalid);
    invalid=c;invalid.far_z=0;reject(p,{},invalid);
    invalid=c;invalid.epsilon=-1;reject(p,{},invalid);
    invalid=c;invalid.width=8193;reject(p,{},invalid);
    reject({}, {},c);
    // Exercise large products at maximum sensor width and depth.
    for(auto dims:{std::pair{8192,2},std::pair{2,8192}}) {
        Camera edge{dims.first,dims.second,16384,0,0,8192,1,upper};
        Data img;
        for(i32 j=0;j<edge.height;++j) for(i32 i=0;i<edge.width;++i)
            img.push_back(project(i,j,(i+j)%2?upper:1,edge));
        for(auto q:{Point{lower,upper,upper},Point{upper,lower,upper},
                    Point{lower,lower,lower},Point{0,0,upper}}) check_frame(img,q,edge);
    }
    std::cout<<"oracle_cases "<<tests<<" per rule; checked + trusted; rejection cases passed\n";
}

void admissions() {
    const Camera c{320,240,280,160,120,140,4096,8192};
    Data all(std::size_t(c.width)*c.height);
    const Point q{0,0,5120};
    Counts empty;
    require(nearest_checked<Rule::joint>(all,q,c,&empty)==Hit{} &&
            empty.audited==all.size() && empty.records==all.size() &&
            !empty.distances,"empty frame cost");
    std::cout<<"all_missing records "<<empty.records<<" audit "<<empty.audited
             <<" distances "<<empty.distances<<'\n';
    Draw gen(2511983);
    u32 present=0;
    for(i32 y=0;y<c.height;++y) for(i32 x=0;x<c.width;++x) if(!gen.next(8)) {
        all[y*c.width+x]=project(x,y,gen.depth(false),c);
        ++present;
    }
    Counts sparse;
    for(u32 i=0;i<7;++i) {
        const auto depth=gen.depth(false);
        const i32 y=gen.next(c.height),x=gen.next(c.width);
        const auto target=project(x,y,depth,c);
        const auto truth=reference(all,target);
        require(nearest_checked<Rule::joint>(all,target,c,&sparse)==truth &&
                nearest_trusted<Rule::rings>(all,target,c)==truth &&
                nearest_trusted<Rule::dual>(all,target,c)==truth,"missing returns mismatch");
    }
    std::cout<<"sparse present "<<present<<" queries 7 records "<<sparse.records
             <<" audit "<<sparse.audited<<" distances "<<sparse.distances<<'\n';

    // A false claim can hide the unique zero: no correct routine can
    // cheaply establish this pointwise producer condition from scratch.
    for(i32 y=0;y<c.height;++y) for(i32 x=0;x<c.width;++x)
        all[y*c.width+x]=project(x,y,5121,c);
    all.back()=q; // only the last pixel is wrong
    reject(all,q,c);
    const auto truth=reference(all,q);
    const auto untrusted=nearest_trusted<Rule::joint>(all,q,c);
    require(truth.d2==0,"bad test fixture");
    std::cout<<"lying_last checked_reject 1 trusted_wrong "<<(truth!=untrusted)<<'\n';
    all.back()=project(c.width-1,c.height-1,5121,c);
    audit(all,c);
    std::reverse(all.begin(),all.end());
    reject(all,q,c);
    std::cout<<"reversed_layout checked_reject 1\n";
}
constexpr const char* name[]={"window","rings","planes","dual","joint"};
template<Rule R>
void count(const Data& p,Camera c,Point q,Hit truth,Counts& work) {
    require(nearest_trusted<R>(p,q,c,&work)==truth,"count replay mismatch");
}
void exercise(i32 w,i32 h,bool skew) {
    constexpr u32 rounds=7;
    Camera c{w,h,7*w/8,w/2,h/2,7*w/16,4096,8192};
    const auto n=u32(w*h);
    Draw gen(1647113+n+u64(skew));
    Data p;p.reserve(n);
    for(i32 y=0;y<h;++y) for(i32 x=0;x<w;++x)
        p.push_back(project(x,y,gen.depth(skew),c));
    audit(p,c); // fixture verification, not a claim of free validation
    const SimdKdTree kd(p,32);
    const stream::BoxTree bvh(p,64);
    const FacetGrid flat(p,8,false,false),facet(p,8);
    const char* kinds[]={"inside","corner","front","behind"};
    for(u32 k=0;k<std::size(kinds);++k) {
        Draw query(2027659+n+u64(skew)+(u64(k+1)<<32));
        Counts work[5]{};
        Count indexes[4]{};
        u64 exact=0;
        for(u32 t=0;t<rounds;++t) {
            i32 x=i32(query.next(w)),y=i32(query.next(h)),z=query.depth(skew);
            if(k==1) {
                x=(t&1)?w+w/8:-w/8;
                y=(t&2)?h+h/8:-h/8;
            }
            if(k==2) z=2048;
            if(k==3) z=-4096;
            const auto q=project(x,y,z,c);
            const auto truth=reference(p,q);
            count<Rule::window>(p,c,q,truth,work[0]);
            count<Rule::rings>(p,c,q,truth,work[1]);
            count<Rule::planes>(p,c,q,truth,work[2]);
            count<Rule::dual>(p,c,q,truth,work[3]);
            count<Rule::joint>(p,c,q,truth,work[4]);
            stream::Stats s;
            require(raw::full(p,q)==truth && raw::scan<true>(p,q)==truth &&
                    stream::nearest(p,q,&s)==truth,"raw baseline mismatch");
            exact+=s.exact;
            require(kd.nearest(q,&indexes[0])==truth && bvh.nearest(q,&indexes[1])==truth &&
                    flat.nearest(q,&indexes[2])==truth && facet.nearest(q,&indexes[3])==truth,
                    "index baseline mismatch");
        }
        auto prefix=[&](const char* m) {
            std::cout<<n<<' '<<(skew?"quartic":"uniform")<<' '<<kinds[k]<<' '<<m<<' ';
        };
        for(u32 i=0;i<5;++i) {
            auto a=work[i];prefix(name[i]);
            std::cout<<a.records<<' '<<a.distances<<' '<<a.tests<<' '<<a.rejected<<' '
                     <<a.pairs<<' '<<a.pair_reject<<" 0 0 0\n";
        }
        prefix("full");std::cout<<u64(n)*rounds<<' '<<u64(n)*rounds<<" 0 0 0 0 0 0 0\n";
        prefix("stripe");std::cout<<u64(n)*rounds<<' '<<exact<<" 0 0 0 0 0 0 0\n";
        const char* titles[]={"kd32","bvh64","flat8","facet8"};
        for(u32 i=0;i<4;++i) {
            auto a=indexes[i];prefix(titles[i]);
            std::cout<<"- "<<a.points<<" 0 0 0 0 "<<a.lanes<<' '<<a.nodes<<' '<<a.cells<<'\n';
        }
    }
}
} // namespace
int main() try {
    correctness();
    admissions();
    std::cout<<"n depth query method records distances boxes rejects pairs pair_reject "
                "index_query_lanes index_query_nodes index_query_cells\n";
    for(i32 w:{128,320}) for(bool skew:{false,true}) exercise(w,w*3/4,skew);
} catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
