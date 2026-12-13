#pragma once
#include "exact_nn.hpp"

// A static, memory-for-latency alternative to query-time cell expansion.
namespace xnn {
class CertifiedGrid {
    using Site = detail::Site;
    struct Box { i32 lo[3], hi[3]; };
    struct Cell { u32 offset=0, n=0; }; // 0: kd fallback, high bit: subdirectory
    // Internal entries pack log2(child pitch), coordinate mask, and stride.
    // Leaf entries store the number of sites in their SIMD packet range.
    static constexpr u32 nested=1u<<31;
    struct Directory {
        Box limits{};
        u32 dims[3]{};
        u32 step=1;
        u64 inv=0;
        u32 index(u32 delta) const {
            // ceil(2^32/step) can overshoot by at most one quotient.
            const u32 approx=u32((u64(delta)*inv)>>32);
            return approx - (approx*step > delta);
        }
        u32 key(u32 x,u32 y,u32 z) const { return x+dims[0]*(y+dims[1]*z); }
        Box box(u32 x,u32 y,u32 z) const {
            Box b;
            u32 k[3]={x,y,z};
            for (int d=0; d<3; ++d) {
                b.lo[d]=limits.lo[d]+i32(k[d]*step);
                b.hi[d]=std::min(limits.hi[d],b.lo[d]+i32(step-1));
            }
            return b;
        }
    } root;
    std::vector<Cell> cells;
    detail::Packed packed;
    SimdKdTree fallback;

    // The advantage of w over p, d(p,q)^2 - d(w,q)^2, is affine in q.
    // At this corner it is MINIMAL, so a losing p can never win in the box.
    static bool loses(const Box& b,const Site& p,const Site& w) {
        const auto pick=[&](int d) { return p.p.axis(d)>w.p.axis(d) ? b.hi[d] : b.lo[d]; };
        const Point q{pick(0),pick(1),pick(2)};
        i64 delta=squared(p.p,q)-squared(w.p,q);
        return delta>0 || (delta==0 && p.id>w.id);
    }
    static i32 midpoint(const Box& b,int d) {
        return b.lo[d] + (b.hi[d]-b.lo[d])/2;
    }
    // Temporary median hierarchy, discarded once the certificates are built.
    struct Builder {
        struct Node {
            detail::Bounds bounds;
            u32 other=0;
            i32 axis=0,plane=0;
        };
        CertifiedGrid& out;
        const std::vector<Point>& sites;
        std::vector<Node> nodes;
        std::vector<Site> sorted;
        static constexpr u32 leaf=12, limit=256;
        std::array<Site,limit> list;
        u32 used=0, budget=0;
        Point center{};
        Site witness{};
        i64 best=0;
        u64 blocks=0;

        u32 build(Site* p,u32 n) {
            const u32 pos=u32(nodes.size());
            nodes.push_back({detail::Bounds(p,p+n)});
            if (n>leaf) {
                const int axis=nodes[pos].bounds.widest();
                auto cmp=[axis](Site a,Site b) { return a.p.axis(axis)<b.p.axis(axis); };
                std::nth_element(p,p+n/2,p+n,cmp);
                nodes[pos].axis=axis;
                nodes[pos].plane=p[n/2].p.axis(axis);
                build(p,n/2);
                nodes[pos].other=build(p+n/2,n-n/2);
            }
            return pos;
        }

        // max_{q in b} (|w-q|^2 - dist(q,node)^2) is separable and
        // convex per axis (a maximum of affine functions). Its maxima
        // are attained at endpoints. A negative value rules out the node.
        static bool excluded(const Box& b,const detail::Bounds& node,Point w) {
            i64 margin=0;
            for (int d=0; d<3; ++d) {
                auto advantage=[&](i32 q) {
                    const i32 r=std::clamp(q,node.lo[d],node.hi[d]);
                    return square(q-w.axis(d))-square(q-r);
                };
                margin+=std::max(advantage(b.lo[d]),advantage(b.hi[d]));
            }
            return margin<0;
        }
        // Near-first only affects construction cost. Updating the witness
        // never invalidates a rejection: the old witness is still a site.
        bool gather(u32 index,const Site* p,u32 n,const Box& b) {
            if (!budget) return false;
            --budget;
            const Node& node=nodes[index];
            if (excluded(b,node.bounds,witness.p)) return true;
            if (n>leaf) {
                auto left=[&] { return gather(index+1,p,n/2,b); };
                auto right=[&] { return gather(node.other,p+n/2,n-n/2,b); };
                return center.axis(node.axis)<node.plane ? left()&&right() : right()&&left();
            }
            for (u32 j=0;j<n;++j) {
                if (loses(b,p[j],witness)) continue;
                if (used==limit) return false;
                list[used++]=p[j];
                const auto distance=squared(center,p[j].p);
                if (distance<best) { witness=p[j]; best=distance; }
            }
            return true;
        }
        // Retain a conservative interval hull for points where p could win.
        // Tighten each coordinate using the largest possible pairwise
        // advantage at the other two coordinates. No floating point.
        static bool trim(Box& b,const Site& p,const Site& w) {
            const auto pick=[&](int d) { return p.p.axis(d)>w.p.axis(d) ? b.hi[d] : b.lo[d]; };
            const Point q{pick(0),pick(1),pick(2)};
            const i64 slack=squared(w.p,q)-squared(p.p,q)-i64(p.id>w.id);
            if (slack<0) return false;
            for (int d=0;d<3;++d) {
                const i64 a=2*(i64(p.p.axis(d))-w.p.axis(d));
                const i64 slope=std::abs(a);
                if (slope*(b.hi[d]-b.lo[d])>slack) {
                    const auto steps=i32(slack/slope);
                    if (a>0) b.lo[d]=b.hi[d]-steps;
                    else b.hi[d]=b.lo[d]+steps;
                }
            }
            return true;
        }
        void certify(u32 ix,const Box& b) {
            center={midpoint(b,0),midpoint(b,1),midpoint(b,2)};
            witness=sorted.front();
            best=squared(center,witness.p);
            budget=4096;
            used=0;
            if (!gather(0,sorted.data(),u32(sorted.size()),b)) return;
            // Additional witnesses only reduce the size of the candidate list.
            std::sort(list.begin(),list.begin()+used,[&](Site a, Site b) {
                return squared(a.p,center)<squared(b.p,center);
            });
            u32 keep=0;
            for (u32 i=0;i<used;++i) {
                bool dominated=false;
                for (u32 j=0;j<keep;++j) if (loses(b,list[i],list[j])) {
                    dominated=true;
                    break;
                }
                if (!dominated) list[keep++]=list[i];
            }
            for (u32 i=keep; i-->0;) {
                Box hull=b;
                for (u32 j=0;j<keep;++j) {
                    if (i!=j && !trim(hull,list[i],list[j])) {
                        list[i]=list[--keep];
                        break;
                    }
                }
            }
            if (!keep || keep>96 || blocks+(keep+7)/8>none) return;
            blocks+=(keep+7)/8;
            out.cells[ix]={out.packed.append(list.data(),keep),keep};
        }
        // A direct child directory jumps across multiple octree levels.
        // Its cell pitch is a power of two dividing the parent's pitch.
        void populate(u32 ix,const Box& b,const Point* p,u32 n,u32 step) {
            if (n<=8 || step==1) { certify(ix,b); return; }
            unsigned shift=std::countr_zero(step);
            while (shift) {
                const u32 width=step>>shift;
                if (width>=32 || width*width*width*4>=n) break;
                --shift;
            }
            const u32 side=step>>shift, num=side*side*side;
            if (side<2 || side>64 || out.cells.size()+num>std::min<u64>(none,4ull*sites.size()+64)) {
                certify(ix,b);
                return;
            }
            const u32 offset=u32(out.cells.size());
            out.cells[ix]={offset,nested|(shift<<16)|((std::bit_ceil(side)-1)<<8)|side};
            out.cells.resize(offset+num);
            auto key=[&](Point q) {
                const u32 x=u32(q.x-b.lo[0])>>shift;
                const u32 y=u32(q.y-b.lo[1])>>shift;
                const u32 z=u32(q.z-b.lo[2])>>shift;
                return x+side*(y+side*z);
            };
            std::vector<u32> ends(num+1);
            for (u32 j=0;j<n;++j) ++ends[key(p[j])+1];
            for (u32 j=1;j<=num;++j) ends[j]+=ends[j-1];
            std::vector<Point> by_cell(n);
            for (u32 j=0;j<n;++j) by_cell[ends[key(p[j])]++]=p[j];
            u32 first=0;
            for (u32 z=0;z<side;++z)
                for (u32 y=0;y<side;++y)
                    for (u32 x=0;x<side;++x) {
                        const u32 i=x+side*(y+side*z);
                        const u32 k[3]={x,y,z};
                        Box child;
                        bool valid=true;
                        for (int d=0;d<3;++d) {
                            child.lo[d]=b.lo[d]+i32(k[d]<<shift);
                            child.hi[d]=std::min(b.hi[d],child.lo[d]+i32((1u<<shift)-1));
                            valid&=child.lo[d]<=child.hi[d];
                        }
                        if (valid) populate(offset+i,child,by_cell.data()+first,ends[i]-first,1u<<shift);
                        first=ends[i];
                    }
        }

        Builder(CertifiedGrid& target,const std::vector<Point>& pts,u32 load)
          : out(target),sites(pts),sorted(detail::sites(pts)) {
            const u32 n=u32(pts.size());
            if (!n) return;
            build(sorted.data(),n);
            const auto& bounds=nodes[0].bounds;
            auto& dir=out.root;
            i32 span[3];
            for (int d=0;d<3;++d) {
                dir.limits.lo[d]=bounds.lo[d];
                dir.limits.hi[d]=bounds.hi[d];
                span[d]=1+bounds.hi[d]-bounds.lo[d];
            }
            const u32 target_size=std::max(1u,n/load);
            auto count=[&](u32 step) {
                u64 product=1;
                for (int d=0;d<3;++d) {
                    dir.dims[d]=1+(span[d]-1)/step;
                    product*=dir.dims[d];
                    if (product>target_size) break;
                }
                return product;
            };
            u32 lo=1,hi=1u<<30;
            while (lo<hi) {
                const auto mid=lo+(hi-lo)/2;
                if (count(mid)>target_size) lo=mid+1;
                else hi=mid;
            }
            // Round up to a power of two or three times a power of two.
            // This allows shift-only indexing inside each root cell.
            const u32 unit=std::max(1u,std::bit_floor(lo)/2);
            lo=((lo+unit-1)/unit)*unit;
            dir.step=lo;
            dir.inv=((1ull<<32)+lo-1)/lo;
            const u32 size=u32(count(lo));
            out.cells.resize(size);
            auto key=[&](Point a) {
                return dir.key(dir.index(a.x-bounds.lo[0]),dir.index(a.y-bounds.lo[1]),
                               dir.index(a.z-bounds.lo[2]));
            };
            std::vector<u32> ends(size+1);
            for (Point p:pts) ++ends[key(p)+1];
            for (u32 i=1;i<=size;++i) ends[i]+=ends[i-1];
            std::vector<Point> by_cell(n);
            for (Point p:pts) by_cell[ends[key(p)]++]=p;
            u32 first=0;
            for (u32 z=0;z<dir.dims[2];++z)
                for (u32 y=0;y<dir.dims[1];++y)
                    for (u32 x=0;x<dir.dims[0];++x) {
                        const auto i=dir.key(x,y,z);
                        populate(i,dir.box(x,y,z),by_cell.data()+first,ends[i]-first,lo);
                        first=ends[i];
                    }
        }
    };
    template<bool Track>
    Cell lookup(Point q,Count* c=nullptr) const {
        const auto& b=root.limits;
        if (cells.empty() || u32(q.x-b.lo[0])>u32(b.hi[0]-b.lo[0]) ||
            u32(q.y-b.lo[1])>u32(b.hi[1]-b.lo[1]) || u32(q.z-b.lo[2])>u32(b.hi[2]-b.lo[2]))
            return {};
        if constexpr(Track) ++c->nodes;
        const u32 dx=q.x-b.lo[0],dy=q.y-b.lo[1],dz=q.z-b.lo[2];
        const u32 x=root.index(dx),y=root.index(dy),z=root.index(dz);
        auto t=cells[root.key(x,y,z)];
        // Nested grids are aligned to powers of two, so each descent
        // reads a known bit range of the original root-cell displacement.
        if (t.n&nested) {
            const u32 u=dx-x*root.step,v=dy-y*root.step,w=dz-z*root.step;
            do {
                const u32 shift=(t.n>>16)&31, mask=(t.n>>8)&255, side=t.n&255;
                const u32 i=(u>>shift)&mask, j=(v>>shift)&mask, k=(w>>shift)&mask;
                t=cells[t.offset+i+side*(j+side*k)];
                if constexpr(Track) ++c->nodes;
            } while(t.n&nested);
        }
        if constexpr(Track) ++c->cells;
        return t;
    }
    template<bool Track>
    Hit finish(Point q,Cell t,Count* c=nullptr) const {
        if (!t.n) {
            if constexpr(Track) ++c->fallback;
            return fallback.nearest(q,c);
        }
        Hit h;
        packed.scan<Track>(t.offset,t.n,q,h,c);
        return h;
    }
public:
    explicit CertifiedGrid(const std::vector<Point>& pts,u32 load=1) : fallback(pts,32) {
        if (!load) throw std::invalid_argument("target load zero");
        Builder builder(*this,pts,load);
        packed.compact();
        cells.shrink_to_fit();
    }
    std::size_t bytes() const {
        return fallback.bytes()+packed.bytes()+cells.capacity()*sizeof(Cell)+sizeof(root);
    }
    Hit nearest(Point q,Count* c=nullptr) const {
        validate(q);
        return c ? finish<true>(q,lookup<true>(q,c),c) : finish<false>(q,lookup<false>(q));
    }
    void nearest_many(const Point* q,std::size_t n,Hit* out) const {
        constexpr unsigned window=32;
        std::array<Cell,window> ready;
        for (std::size_t start=0;start<n;start+=window) {
            const auto m=std::min<std::size_t>(window,n-start);
            for (u32 i=0;i<m;++i) {
                auto p=q[start+i];
                validate(p);
                const auto t=lookup<false>(p);
                ready[i]=t;
                if (t.n) packed.prefetch_blocks(t.offset,t.n);
            }
            for (u32 i=0;i<m;++i)
                out[start+i]=finish<false>(q[start+i],ready[i]);
        }
    }
};
} // namespace xnn
