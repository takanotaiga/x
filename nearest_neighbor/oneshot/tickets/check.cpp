#include "tickets.hpp"
#include "data.hpp"
#include <iostream>

using namespace xnn;
namespace {
using tickets::tile;
void ensure(bool b) { if(!b) throw std::runtime_error("ticket check failed"); }
Hit oracle(tickets::View input,Point q) {
    Hit h;
    for(u32 i=0;i<input.size();++i) {
        auto term=[](i64 x) {return x*x;};
        Point p=input[i];
        auto d=term(i64(p.x)-q.x)+term(i64(p.y)-q.y)+term(i64(p.z)-q.z);
        if(d<h.d2) h={d,i};
    }
    return h;
}
} // namespace
int main() {
    tickets::Pool pool;
    u32 tested=0,rejected=0;
    auto call=[&](tickets::View input,Point q,bool cold) {
        std::array<u32,2> counts{};
        auto h=cold?tickets::launch(input,q,&counts):pool.nearest(input,q,&counts);
        ensure(counts[0]+counts[1]==input.size());
        ensure(h==oracle(input,q));
        ++tested;
    };
    auto bad=[&](tickets::View input,Point q,bool cold) {
        try {call(input,q,cold);}
        catch(const std::out_of_range&) {++rejected;return;}
        throw std::runtime_error("accepted invalid input");
    };
    stream::Data gen(605122);
    for(auto law:{"broad","skew30","clustered","needle"}) {
        for(u32 n:{0u,1u,15u,16u,31u,32u,33u,47u,63u,64u,65u,127u,193u,
                   tile-1,tile,tile+1,2*tile,3*tile+37,7*tile+5}) {
            auto data=gen.generate(n+16,law);
            for(u32 offset=0;offset<16;++offset)
                call(tickets::View(data).subspan(offset,n),gen.sample(law),offset==2);
        }
    }
    std::vector<Point> input(tile*4+39,{upper,upper,upper});
    const Point q{lower,lower,lower};
    call(input,q,true);
    for(bool cold:{false,true}) {
        for(u32 at:{0u,1u,31u,35u,tile-1,tile+11,2*tile,4*tile+38}) {
            auto copy=input;
            copy[at]=q;
            call(copy,q,cold);
            copy[3*tile+5]=q;
            call(copy,q,cold);
            copy[at]={lower,lower+1,lower};
            copy[3*tile+5]={lower+1,lower,lower};
            call(copy,q,cold);
        }
        input[0]=q;
        bad(input,{0,lower-1,0},cold);
        for(auto value:{lower-1,upper+1,INT32_MIN,INT32_MAX}) {
            for(int d=0;d<3;++d) for(u32 i:{4u,63u,tile-1,tile+17,2*tile,4*tile+38}) {
                auto& p=input[i];
                auto saved=p;
                (d==0?p.x:d==1?p.y:p.z)=value;
                bad(input,q,cold);
                p=saved;
                call(input,q,cold);
            }
        }
    }
    // Deterministically exercise both worker and owner exceptions.
    for(int lane:{0,1}) for(auto* t:{&pool,static_cast<tickets::Pool*>(nullptr)}) {
        auto reject=[&](u32 i,auto,Point,u32,Hit&){if(i==u32(lane)) throw std::out_of_range("lane");};
        try {tickets::impl::execute<true>(t,input,q,reject);ensure(false);}
        catch(const std::out_of_range&) {++rejected;}
        call(input,q,!t);
    }
    std::cout<<tested<<" valid ticket calls, "<<rejected<<" expected rejections\n";
}
