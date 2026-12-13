#pragma once
#include "exact_nn.hpp"

// Independent top-down AABB hierarchy with two-store split construction,
// conservative distance-to-child pruning and the common exact SIMD leaves.
namespace xnn::stream {
class BoxTree {
    using Site=detail::Site;
    struct Node {
        detail::Bounds box;
        u32 offset=0, count=0;
        i64 bound(Point q) const {
            auto gap=[&](int d) {
                return std::max({box.lo[d]-q.axis(d),q.axis(d)-box.hi[d],0});
            };
            return square(gap(0))+square(gap(1))+square(gap(2));
        }
    };
    std::vector<Node> nodes;
    detail::Packed packets;
    u32 build(Site* p,Site* tmp,u32 n,u32 leaf) {
        const auto ix=static_cast<u32>(nodes.size());
        const auto b=detail::Bounds(p,p+n);
        nodes.push_back({b});
        if(n<=leaf) {
            nodes[ix].offset=packets.append(p,n);
            nodes[ix].count=n;
            return ix;
        }
        const int d=b.widest();
        const i32 plane=b.lo[d]+(b.hi[d]-b.lo[d])/2;
        u32 lo=0,hi=n;
        // For every input there is at least one unfilled output position.
        // Only one cursor advances; the other copy is overwritten.
        auto split=[&]<int axis>() {
            for(u32 i=0;i<n;++i) {
                const auto s=p[i];
                const bool left=s.p.axis(axis)<=plane;
                tmp[lo]=s; tmp[hi-1]=s;
                lo+=left;
                hi-=!left;
            }
        };
        if(d==0) split.operator()<0>();
        else if(d==1) split.operator()<1>();
        else split.operator()<2>();
        // Control depth on pathological skinny or coincident data.
        if(std::min(lo,n-lo)<(n+7)/8) {
            lo=n/2;
            std::nth_element(tmp,tmp+lo,tmp+n,[d](const Site& a,const Site& b) {
                return a.p.axis(d)<b.p.axis(d);
            });
        }
        build(tmp,p,lo,leaf);
        const u32 right=build(tmp+lo,p+lo,n-lo,leaf);
        nodes[ix].offset=right;
        return ix;
    }
    template<bool Track>
    void visit(u32 i,Point q,Hit& h,Count* c) const {
        const auto& a=nodes[i];
        if constexpr(Track) ++c->nodes;
        if(a.count) { packets.scan<Track>(a.offset,a.count,q,h,c); return; }
        u32 x=i+1,y=a.offset;
        i64 l=nodes[x].bound(q),r=nodes[y].bound(q);
        if(r<l) {std::swap(l,r);std::swap(x,y);}
        if(l<=h.d2) visit<Track>(x,q,h,c);
        if(r<=h.d2) visit<Track>(y,q,h,c);
    }
public:
    explicit BoxTree(const std::vector<Point>& p,u32 leaf=64) {
        if(!leaf) throw std::invalid_argument("leaf size zero");
        auto data=detail::sites(p);
        if(data.empty()) return;
        std::vector<Site> tmp(data.size());
        build(data.data(),tmp.data(),static_cast<u32>(data.size()),leaf);
        nodes.shrink_to_fit();
        packets.compact();
    }
    Hit nearest(Point q,Count* c=nullptr) const {
        validate(q);
        Hit h;
        if(!nodes.empty()) {
            if(c) visit<true>(0,q,h,c); else visit<false>(0,q,h,nullptr);
        }
        return h;
    }
    std::size_t bytes() const {return nodes.capacity()*sizeof(Node)+packets.bytes();}
};
} // namespace xnn::stream
