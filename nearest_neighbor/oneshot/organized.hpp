#pragma once
// Exact 1-NN on native row-major pinhole XYZ frames, not arbitrary AoS.
// See ORGANIZED.md for the producer contract. No timing, camera calibration
// or per-frame index is hidden in these routines.
#include "exact_nn.hpp"
#include <span>

namespace xnn::organized {
using Wide=__int128_t;
struct Camera {
    i32 width,height,f,cx,cy,epsilon,near_z,far_z;
    void check(std::size_t count) const {
        if(width<1 || width>8192 || height<1 || height>8192 ||
           f<1 || f>16384 || cx<0 || cx>=width || cy<0 || cy>=height ||
           epsilon<0 || epsilon>(1<<30) || near_z<1 ||
           far_z<near_z || far_z>upper || count!=std::size_t(width)*height)
            throw std::invalid_argument("invalid organized frame shape or calibration");
    }
};
struct Counts {
    u64 records=0;       // attempted site reads, including a repeated seed and holes
    u64 distances=0;     // complete 3D squared distances
    u64 tests=0;         // tested angular rectangles
    u64 pairs=0;         // simultaneous two-normal tests
    u64 rejected=0;      // pruned rectangles, including two-normal pruning
    u64 pair_reject=0;
    u64 audited=0;       // all rows if checked entry point used
};
enum class Rule { window, rings, planes, dual, joint };

// Optional O(N) verification, never implied by nearest_trusted().
inline void audit(std::span<const Point> p,Camera c) {
    c.check(p.size());
    for(i32 y=0;y<c.height;++y) for(i32 x=0;x<c.width;++x) {
        const auto a=p[std::size_t(y)*c.width+x];
        validate(a);
        if(a==Point{}) continue; // sole missing-depth representation
        if(a.z<c.near_z || a.z>c.far_z ||
           std::abs(i64(c.f)*a.x-i64(x-c.cx)*a.z)>c.epsilon ||
           std::abs(i64(c.f)*a.y-i64(y-c.cy)*a.z)>c.epsilon)
            throw std::invalid_argument("site violates producer projection/depth contract");
    }
}

namespace impl {
struct Rect {i32 x0,x1,y0,y1;}; // inclusive pixel bounds
struct Plane {
    i64 violation; // n dot q0 - epsilon
    i64 z;         // n's depth coefficient, transverse coefficient +/- f
};
inline Plane violated(i64 q,i64 z,i32 lo,i32 hi,i32 center,i32 epsilon) {
    // q is already f times the appropriate transverse coordinate.
    const i64 a=lo-center,b=hi-center;
    const i64 left=a*z-q-epsilon;
    if(left>0) return {left,a};
    const i64 right=q-b*z-epsilon;
    return right>0?Plane{right,-b}:Plane{};
}
template<Rule R,bool Track>
class Search {
    std::span<const Point> p;
    Point q;
    Camera c;
    Counts* stats;
    Hit h;
    const i64 x,y,z,base,ff;
    const i32 px,py;
    static i32 project(i64 a,i64 depth,i32 center,i32 n) {
        // Nearest projected pixel, rejecting no candidates. Exact integer
        // rounding to nearest (ties away from zero before clamping).
        const i64 k=(a>=0?a+depth/2:a-depth/2)/depth;
        return i32(std::clamp(k+center,i64(0),i64(n-1)));
    }
    void scan(Rect box) {
        for(i32 j=box.y0;j<=box.y1;++j) {
            const i32 off=j*c.width;
            for(i32 i=box.x0;i<=box.x1;++i) {
                const u32 id=u32(off+i);
                const auto point=p[id];
                if constexpr(Track) ++stats->records;
                if(point.z==0) continue;
                if constexpr(Track) ++stats->distances;
                h.offer(squared(point,q),id);
            }
        }
    }
    bool prune(Rect t) {
        if constexpr(Track) ++stats->tests;
        if(h.id==none) return false;
        const i64 budget=h.d2-base;
        // All valid candidates have at least the clamped-depth penalty.
        if(budget<0) throw std::logic_error("invalid depth contract");
        auto reject=[&] {
            if constexpr(Track) ++stats->rejected;
            return true;
        };
        const auto a=violated(x,z,t.x0,t.x1,c.cx,c.epsilon);
        const auto b=violated(y,z,t.y0,t.y1,c.cy,c.epsilon);
        const i64 aa=ff+a.z*a.z,bb=ff+b.z*b.z;
        if((a.violation && Wide(a.violation)*a.violation>Wide(budget)*aa) ||
           (b.violation && Wide(b.violation)*b.violation>Wide(budget)*bb)) return reject();
        if constexpr(R==Rule::dual || R==Rule::joint) {
            if(a.violation && b.violation) {
                if constexpr(Track) ++stats->pairs;
                const i64 ab=a.z*b.z;
                const Wide m=Wide(bb)*a.violation-Wide(ab)*b.violation;
                const Wide n=Wide(aa)*b.violation-Wide(ab)*a.violation;
                const i64 det=aa*bb-ab*ab;
                if(m>0 && n>0 && m*a.violation+n*b.violation>Wide(budget)*det) {
                    if constexpr(Track) ++stats->pair_reject;
                    return reject();
                }
            }
        }
        return false;
    }
    // A projection-only baseline. Each cut excludes an entire certified
    // prefix/suffix. Failure to cut is conservative even if the point is
    // behind the image or the projection is too broad for monotonicity.
    Rect window() {
        Rect t{0,c.width-1,0,c.height-1};
        auto cut=[&](bool horiz,bool from_left) {
            auto& lo=horiz?t.x0:t.y0;
            auto& hi=horiz?t.x1:t.y1;
            i32 l=lo,r=hi;
            while(l<r) {
                auto section=t;
                if(from_left) {
                    const auto mid=(l+r)/2;
                    (horiz?section.x1:section.y1)=mid;
                    if(prune(section)) {l=mid+1;lo=l;}
                    else r=mid;
                } else {
                    const auto mid=(l+r+1)/2;
                    (horiz?section.x0:section.y0)=mid;
                    if(prune(section)) {r=mid-1;hi=r;}
                    else l=mid;
                }
            }
        };
        if(h.id!=none) {
            cut(true,true);cut(true,false);
            cut(false,true);cut(false,false);
        }
        return t;
    }
    void rings() {
        // Expand a ring on each side only if the *whole unvisited strip*
        // cannot be certified. Strict distance tests preserve earliest ties.
        Rect t{px,px,py,py};
        bool l=true,r=true,u=true,d=true;
        while(l || r || u || d) {
            if(l) {
                l=t.x0>0 && !prune({0,t.x0-1,0,c.height-1});
                if(l) {--t.x0;scan({t.x0,t.x0,t.y0,t.y1});}
            }
            if(r) {
                r=t.x1+1<c.width && !prune({t.x1+1,c.width-1,0,c.height-1});
                if(r) {++t.x1;scan({t.x1,t.x1,t.y0,t.y1});}
            }
            if(u) {
                u=t.y0>0 && !prune({0,c.width-1,0,t.y0-1});
                if(u) {--t.y0;scan({t.x0,t.x1,t.y0,t.y0});}
            }
            if(d) {
                d=t.y1+1<c.height && !prune({0,c.width-1,t.y1+1,c.height-1});
                if(d) {++t.y1;scan({t.x0,t.x1,t.y1,t.y1});}
            }
        }
    }
    void descend(Rect t) {
        if(prune(t)) return;
        const auto dx=t.x1-t.x0+1,dy=t.y1-t.y0+1;
        if(dx*dy<=16) {scan(t);return;}
        auto a=t,b=t;
        if(dx>=dy) {
            a.x1=(t.x0+t.x1)/2;b.x0=a.x1+1;
            if(px>a.x1) std::swap(a,b);
        } else {
            a.y1=(t.y0+t.y1)/2;b.y0=a.y1+1;
            if(py>a.y1) std::swap(a,b);
        }
        descend(a);descend(b);
    }
public:
    Search(std::span<const Point> sites,Point query,Camera camera,Counts* work):
        p(sites),q(query),c(camera),stats(work),x(i64(c.f)*q.x),y(i64(c.f)*q.y),
        z(std::clamp(q.z,c.near_z,c.far_z)),base(square(z-q.z)),ff(i64(c.f)*c.f),
        px(project(x,z,c.cx,c.width)),py(project(y,z,c.cy,c.height)) {}
    Hit run() {
        scan({px,px,py,py});
        if constexpr(R==Rule::window) scan(window());
        else if constexpr(R==Rule::rings || R==Rule::joint) rings();
        else descend({0,c.width-1,0,c.height-1});
        return h;
    }
};
} // namespace impl

// Caller guarantees audit(p,c) would pass; no hidden full-frame scan.
template<Rule R=Rule::joint>
inline Hit nearest_trusted(std::span<const Point> p,Point q,Camera c,Counts* stats=nullptr) {
    c.check(p.size());validate(q);
    if(stats) return impl::Search<R,true>(p,q,c,stats).run();
    return impl::Search<R,false>(p,q,c,nullptr).run();
}
template<Rule R=Rule::joint>
inline Hit nearest_checked(std::span<const Point> p,Point q,Camera c,Counts* stats=nullptr) {
    audit(p,c);
    if(stats) stats->audited+=p.size();
    return nearest_trusted<R>(p,q,c,stats);
}
} // namespace xnn::organized
