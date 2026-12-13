#define XNN_RAW_TYPES_ONLY
#include "parallel.hpp"
#include "data.hpp"
#include <iostream>

int main() try {
    using namespace xnn;
    using namespace xnn::parallel;
    stream::Data data(179551);
    u32 count=0;
    auto demand=[](bool ok){if(!ok) throw std::runtime_error("incorrect parallel result");};
    auto invalid=[](auto&& fn){
        try {(void)fn();} catch(const std::out_of_range&) {return;}
        throw std::runtime_error("missed signed-30 validation");
    };
    auto bad=[](auto&& fn){
        try {(void)fn();} catch(const std::invalid_argument&) {return;}
        throw std::runtime_error("invalid configuration accepted");
    };
    bad([]{Pool p(0);});
    bad([]{Pool p(65);});
    bad([]{return launch({},{},0);});
    bad([]{return launch({},{},2,nullptr);});
    for(u32 width:{1,2,3,4}) {
        Pool pool(width);
        bad([&]{return pool.nearest({},{},nullptr);});
        invalid([&]{return pool.nearest({},{lower-1,0,0});});
        invalid([&]{return launch({},{0,0,upper+1},width);});
        std::vector<Kernel> choices={stripe};
#ifdef XNN_STREAM8
        choices.push_back(eight);
#endif
        for(auto fn:choices) {
            for(auto n:{0,1,2,3,7,31,32,33,64,65,95,96,97,511,512,513,544,1057,2113,8193}) {
                for(auto law:{"broad","uniform","skew30","clustered","needle","line"}) {
                    auto pts=data.generate(n,law);
                    auto q=data.sample(law);
                    auto truth=brute_force(pts,q);
                    demand(pool.nearest(pts,q,fn)==truth);
                    if(std::string_view(law)=="broad")
                        demand(launch(pts,q,width,fn)==truth);
                    ++count;
                }
            }
            // Every shard gets an equal-distance candidate. Force a
            // zero distance in shard 0, then inject an error elsewhere.
            std::vector<Point> p(2177,{upper,upper,upper});
            for(u32 i=0;i<width;++i)
                p[(i+1)*p.size()/width-1]={i%2?-1:1,0,0};
            auto truth=brute_force(p,{});
            demand(pool.nearest(p,{},fn)==truth && launch(p,{},width,fn)==truth);
            p[0]={};
            for(u32 i=0;i<width;++i) {
                const u32 k=(i+1)*p.size()/width-3;
                const auto safe=p[k];
                p[k]={0,INT32_MIN,0};
                invalid([&]{return pool.nearest(p,{},fn);});
                invalid([&]{return launch(p,{},width,fn);});
                p[k]=safe;
                demand(pool.nearest(p,{},fn)==Hit{0,0});
            }
        }
    }
    std::cout<<"ok: "<<count<<" random pool queries plus launches, validation, reuse and cross-shard ties\n";
} catch(const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
