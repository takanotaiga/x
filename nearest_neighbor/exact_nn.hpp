#pragma once
// Exact static 3-D Euclidean 1-NN, with original input index as tie breaker.
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <utility>
#include <vector>
#if defined(__AVX2__) || defined(__AVX512F__)
#include <immintrin.h>
#endif

namespace xnn {
using i32 = std::int32_t;
using u32 = std::uint32_t;
using i64 = std::int64_t;
using u64 = std::uint64_t;

constexpr i32 lower = -(1 << 29), upper = (1 << 29) - 1;
constexpr u32 none = std::numeric_limits<u32>::max();
struct Point {
    i32 x, y, z;
    i32 axis(int d) const { return d == 0 ? x : d == 1 ? y : z; }
    friend bool operator==(Point, Point) = default;
};
inline void validate(Point p) {
    if (p.x < lower || p.x > upper || p.y < lower || p.y > upper ||
        p.z < lower || p.z > upper) throw std::out_of_range("expected signed 30-bit coordinates");
}
inline i64 square(i64 x) { return x * x; }
inline i64 squared(Point a, Point b) {
    return square(i64(a.x) - b.x) + square(i64(a.y) - b.y) + square(i64(a.z) - b.z);
}
struct Hit {
    i64 d2 = std::numeric_limits<i64>::max();
    u32 id = none;
    friend bool operator==(Hit, Hit) = default;
    void offer(i64 d, u32 i) {
        if (d < d2 || (d == d2 && i < id)) { d2 = d; id = i; }
    }
};
struct Count {
    u64 nodes = 0;       // directories/kd nodes entered, including kd leaves
    u64 cells = 0;       // terminal directory entries examined
    u64 points = 0;      // logical candidate distances, excluding padding
    u64 lanes = 0;       // physical point lanes including SIMD padding
};
inline Hit brute_force(const std::vector<Point>& points, Point q) {
    validate(q);
    if (points.size() > none) throw std::length_error("point count too large");
    Hit h;
    for (u32 i = 0; i < points.size(); ++i) {
        validate(points[i]);
        h.offer(squared(points[i], q), i);
    }
    return h;
}
namespace detail {
struct Site { Point p; u32 id; };
inline std::vector<Site> sites(const std::vector<Point>& pts) {
    if (pts.size() > (1u << 29)) throw std::length_error("at most 2^29 sites");
    std::vector<Site> out;
    out.reserve(pts.size());
    for (u32 i = 0; i < pts.size(); ++i) {
        validate(pts[i]);
        out.push_back({pts[i], i});
    }
    return out;
}
struct Bounds {
    i32 lo[3], hi[3];
    Bounds(const Site* first, const Site* last) {
        for (int d=0; d<3; ++d) lo[d] = hi[d] = first->p.axis(d);
        for (++first; first != last; ++first) {
            for (int d=0; d<3; ++d) {
                lo[d] = std::min(lo[d], first->p.axis(d));
                hi[d] = std::max(hi[d], first->p.axis(d));
            }
        }
    }
    int widest() const {
        int d = hi[1] - lo[1] > hi[0] - lo[0];
        return hi[2] - lo[2] > hi[d] - lo[d] ? 2 : d;
    }
};
struct alignas(64) Block {
    i32 x[8], y[8], z[8];
    u32 id[8];
};
class Packed {
    std::vector<Block> blocks;
public:
    static const char* isa() {
#if defined(__AVX512F__)
        return "AVX512F";
#elif defined(__AVX2__)
        return "AVX2";
#else
        return "scalar";
#endif
    }
    std::size_t bytes() const { return blocks.capacity() * sizeof(Block); }
    u32 append(const Site* p, u32 n) {
        const auto offset = static_cast<u32>(blocks.size());
        for (u32 i=0; i<n; i+=8) {
            auto& b = blocks.emplace_back();
            for (u32 j=0; j<8; ++j) {
                // Last-site padding is a duplicate of a real, eligible candidate.
                const auto& a = p[std::min(i+j, n-1)];
                b.x[j]=a.p.x; b.y[j]=a.p.y; b.z[j]=a.p.z; b.id[j]=a.id;
            }
        }
        return offset;
    }
    void compact() { blocks.shrink_to_fit(); }
    template<bool Track>
    inline void scan(u32 offset, u32 n, Point q, Hit& h, Count* c) const {
        if constexpr(Track) { c->points += n; c->lanes += ((n + 7) & ~u32(7)); }
        const Block* b = blocks.data() + offset;
#if defined(__AVX512F__)
        const auto dx = _mm256_set1_epi32(q.x), dy = _mm256_set1_epi32(q.y), dz = _mm256_set1_epi32(q.z);
        auto term = [] (const i32* p, __m256i v) {
            auto w = _mm512_cvtepi32_epi64(_mm256_sub_epi32(_mm256_load_si256(
                            reinterpret_cast<const __m256i*>(p)),v));
            return _mm512_mul_epi32(w,w);
        };
        for (u32 i=0; i<n; i+=8,++b) {
            auto d = _mm512_add_epi64(_mm512_add_epi64(term(b->x,dx),term(b->y,dy)),term(b->z,dz));
            auto mask = unsigned(_mm512_cmp_epi64_mask(d,_mm512_set1_epi64(h.d2),_MM_CMPINT_LE));
            if (!mask) continue;
            alignas(64) i64 lanes[8];
            _mm512_store_si512(lanes,d);
            do {
                auto j=std::countr_zero(mask);
                h.offer(lanes[j],b->id[j]);
                mask &= mask-1;
            } while (mask);
        }
#elif defined(__AVX2__)
        const auto dx = _mm256_set1_epi32(q.x), dy = _mm256_set1_epi32(q.y), dz = _mm256_set1_epi32(q.z);
        auto sub = [] (const i32* p, __m256i v) {
            return _mm256_sub_epi32(_mm256_load_si256(reinterpret_cast<const __m256i*>(p)),v);
        };
        auto sum = [] (__m256i x, __m256i y, __m256i z) {
            return _mm256_add_epi64(_mm256_add_epi64(_mm256_mul_epi32(x,x),_mm256_mul_epi32(y,y)),
                                   _mm256_mul_epi32(z,z));
        };
        for (u32 i=0; i<n; i+=8,++b) {
            auto x = sub(b->x,dx), y = sub(b->y,dy), z = sub(b->z,dz);
            auto even=sum(x,y,z);
            auto odd=sum(_mm256_srli_epi64(x,32),_mm256_srli_epi64(y,32),_mm256_srli_epi64(z,32));
            auto limit = _mm256_set1_epi64x(h.d2);
            auto active = [limit] (__m256i d) {
                return 15u ^ unsigned(_mm256_movemask_pd(_mm256_castsi256_pd(_mm256_cmpgt_epi64(d,limit))));
            };
            unsigned mask = active(even) | (active(odd) << 4);
            if (!mask) continue;
            alignas(32) i64 lanes[8];
            _mm256_store_si256(reinterpret_cast<__m256i*>(lanes), even);
            _mm256_store_si256(reinterpret_cast<__m256i*>(lanes+4), odd);
            do {
                auto j=std::countr_zero(mask);
                h.offer(lanes[j],b->id[2*(j&3)+(j>>2)]);
                mask &= mask-1;
            } while (mask);
        }
#else
        for (u32 i=0;i<n;++i) {
            const auto& a = b[i/8];
            const auto j = i%8;
            h.offer(squared({a.x[j],a.y[j],a.z[j]},q),a.id[j]);
        }
        if constexpr(Track) c->lanes -= (8-n%8)%8;
#endif
    }
};
} // namespace detail
inline const char* isa() { return detail::Packed::isa(); }

// Median partitions along the widest data extent, implicit near child,
// sibling plane and accumulated split-box pruning. Both methods share Packed.
class SimdKdTree {
    struct Node { i32 plane; u32 other, axis, size; };
    std::vector<Node> nodes;
    detail::Packed points;
    u32 build(detail::Site* p, u32 n, u32 bucket) {
        auto index = static_cast<u32>(nodes.size());
        nodes.emplace_back();
        if (n <= bucket) {
            nodes[index] = {0,points.append(p,n),0,n};
            return index;
        }
        const int axis = detail::Bounds(p,p+n).widest();
        const u32 mid = n/2;
        std::nth_element(p,p+mid,p+n,[axis](auto a, auto b) { return a.p.axis(axis)<b.p.axis(axis); });
        const i32 plane = p[mid].p.axis(axis);
        build(p,mid,bucket);
        auto other = build(p+mid,n-mid,bucket);
        nodes[index] = {plane,other,static_cast<u32>(axis),0};
        return index;
    }
    template<bool Track>
    void visit(u32 node, Point q, i64 lower_bound, i64* axis_d2, Hit& h, Count* c) const {
        if constexpr(Track) ++c->nodes;
        const auto t = nodes[node];
        if (t.size) { points.scan<Track>(t.other,t.size,q,h,c); return; }
        i64 dx = i64(q.axis(t.axis)) - t.plane;
        u32 near = node+1, far = t.other;
        if (dx >= 0) std::swap(near,far);
        visit<Track>(near,q,lower_bound,axis_d2,h,c);
        const auto old = axis_d2[t.axis];
        const i64 bound = lower_bound-old+square(dx);
        if (bound <= h.d2) {
            axis_d2[t.axis] = square(dx);
            visit<Track>(far,q,bound,axis_d2,h,c);
            axis_d2[t.axis] = old;
        }
    }
public:
    explicit SimdKdTree(const std::vector<Point>& data, u32 bucket=32) {
        if (!bucket) throw std::invalid_argument("bucket size zero");
        auto p=detail::sites(data);
        if (!p.empty()) build(p.data(),static_cast<u32>(p.size()),bucket);
        nodes.shrink_to_fit();
        points.compact();
    }
    std::size_t bytes() const { return nodes.capacity()*sizeof(Node) + points.bytes(); }
    Hit nearest(Point q, Count* c=nullptr) const {
        validate(q);
        Hit h;
        i64 axes[3]{};
        if (!nodes.empty()) {
            if (c) visit<true>(0,q,0,axes,h,c); else visit<false>(0,q,0,axes,h,nullptr);
        }
        return h;
    }
};

// Adaptive exact-grid directories. Each cell stores a packed span, or a
// pointer to its own direct-addressed finer directory when overly dense.
class FacetGrid {
    struct Cell { u32 offset = 0, n = 0; }; // none marks a nested directory
    struct Grid {
        i32 lo[3];
        u32 dim[3];
        u32 step, offset;
        u64 inv;
        u32 index(u32 delta) const {
            // ceil(2^32 / step) overestimates the quotient by at most one.
            const u32 r=static_cast<u32>((u64(delta)*inv)>>32);
            return r - (r*step > delta);
        }
        u32 locate(int axis, i32 value) const {
            const auto delta = std::max<i32>(0, value-lo[axis]);
            return std::min(dim[axis]-1,index(static_cast<u32>(delta)));
        }
        u32 cell(Point p) const {
            return locate(0,p.x) + dim[0]*(locate(1,p.y)+dim[1]*locate(2,p.z));
        }
    };
    std::vector<Grid> grids;
    std::vector<Cell> cells;
    detail::Packed points;
    u32 fill(detail::Site* p, u32 count, unsigned load) {
        const auto b = detail::Bounds(p,p+count);
        const auto widest = b.widest();
        const u32 span = b.hi[widest] - b.lo[widest] + 1;
        const u32 side = std::max(2u,static_cast<u32>(std::ceil(std::cbrt(double(count)/load))));
        Grid g{};
        g.step = (span+side-1)/side;
        g.inv = ((1ull<<32)+g.step-1)/g.step;
        u32 num=1;
        for (int d=0;d<3;++d) {
            g.lo[d] = b.lo[d];
            g.dim[d] = (u32(b.hi[d]-b.lo[d])+g.step)/g.step;
            num*=g.dim[d];
        }
        if (u64(cells.size())+num > none) throw std::length_error("grid too large");
        g.offset=static_cast<u32>(cells.size());
        auto node=static_cast<u32>(grids.size());
        grids.push_back(g);
        cells.resize(cells.size()+num);
        std::vector<u32> end(num,0);
        for (u32 i=0;i<count;++i) ++end[g.cell(p[i].p)];
        u32 sum=0;
        for (auto& x:end) { sum+=x; x=sum; }
        // Partition into consecutive buckets without sorting coordinates.
        std::vector<detail::Site> ordered(count);
        for (u32 i=0;i<count;++i) ordered[--end[g.cell(p[i].p)]]=p[i];
        for (u32 i=0;i<num;++i) {
            auto n = (i+1<num?end[i+1]:count)-end[i];
            if (!n) continue;
            auto first=ordered.data()+end[i];
            Cell target;
            if (n>64 && g.step>1) {
                target={fill(first,n,load),none};
            } else {
                // At unit pitch all sites coincide. Scatter above reversed
                // their order, so explicitly preserve the least input index.
                if (g.step==1 && n>1) {
                    first=std::min_element(first,first+n,[](auto a,auto b){ return a.id<b.id; });
                    n=1;
                }
                target={points.append(first,n),n};
            }
            cells[g.offset+i]=target;
        }
        return node;
    }
    template<bool Track>
    inline void scan(u32 index, Point q, Hit& best, Count* c) const {
        if constexpr(Track) ++c->cells;
        const auto cell=cells[index];
        if (!cell.n) return;
        if (cell.n == none) visit<Track>(cell.offset,q,best,c);
        else points.scan<Track>(cell.offset,cell.n,q,best,c);
    }
    // Sorted clipped intervals on one axis. A shrinking threshold never
    // requires re-visiting a range that failed its conservative lower bound.
    template<class Fn>
    static inline void enumerate(const Grid& g, int d, i32 q, u32 home, i64 base,
                                 const Hit& best, Fn fn) {
        const i64 lo = g.lo[d]+i64(home)*g.step, hi = lo+g.step-1;
        const i64 center = base+square(std::max({lo-q, i64(q)-hi, i64(0)}));
        if (center > best.d2) return;
        fn(home,center);
        for (u32 i=home; i>0;) {
            auto dist = base+square(i64(q)-lo+1+i64(home-i)*g.step);
            if (dist>best.d2) break;
            fn(--i,dist);
        }
        for (u32 i=home+1;i<g.dim[d];++i) {
            auto dist = base+square(hi+1-q+i64(i-home-1)*g.step);
            if (dist>best.d2) break;
            fn(i,dist);
        }
    }
    template<bool Track>
    void visit(u32 node, Point q, Hit& best, Count* c) const {
        if constexpr(Track) ++c->nodes;
        const Grid& g=grids[node];
        const auto x=g.locate(0,q.x), y=g.locate(1,q.y), z=g.locate(2,q.z);
        const auto home=g.offset+x+g.dim[0]*(y+g.dim[1]*z);
        scan<Track>(home,q,best,c);
        // Within half a pitch, at most one adjacent cell per axis is
        // reachable. Absent faces receive an unreachable squared distance.
        if (best.d2<=square(g.step/2)) {
            struct Face { u32 offset; i64 d; };
            auto face = [&](int axis, u32 i, u32 stride) -> Face {
                const i64 t = i64(q.axis(axis))-g.lo[axis]-i64(i)*g.step;
                const bool neg = t+1<=i64(g.step)-t;
                if (neg ? i==0 : i+1==g.dim[axis]) return {0, i64(1)<<61};
                return {neg ? 0u-stride : stride, square(neg?t+1:i64(g.step)-t)};
            };
            const auto a=face(0,x,1), b=face(1,y,g.dim[0]), f=face(2,z,g.dim[0]*g.dim[1]);
            if (a.d<=best.d2) scan<Track>(home+a.offset,q,best,c);
            if (b.d<=best.d2) scan<Track>(home+b.offset,q,best,c);
            if (f.d<=best.d2) scan<Track>(home+f.offset,q,best,c);
            if (a.d+b.d<=best.d2) scan<Track>(home+a.offset+b.offset,q,best,c);
            if (a.d+f.d<=best.d2) scan<Track>(home+a.offset+f.offset,q,best,c);
            if (b.d+f.d<=best.d2) scan<Track>(home+b.offset+f.offset,q,best,c);
            if (a.d+b.d+f.d<=best.d2) scan<Track>(home+a.offset+b.offset+f.offset,q,best,c);
            return;
        }
        enumerate(g,2,q.z,z,0,best,[&](u32 iz,i64 dz){
            enumerate(g,1,q.y,y,dz,best,[&](u32 iy,i64 dy){
                const u32 row=g.offset+g.dim[0]*(iy+g.dim[1]*iz);
                enumerate(g,0,q.x,x,dy,best,[&](u32 ix,i64){
                    if (row+ix!=home) scan<Track>(row+ix,q,best,c);
                });
            });
        });
    }
public:
    explicit FacetGrid(const std::vector<Point>& data, unsigned load=8) {
        if (!load || load>64) throw std::invalid_argument("load outside [1,64]");
        auto p=detail::sites(data);
        if (!p.empty()) fill(p.data(),static_cast<u32>(p.size()),load);
        grids.shrink_to_fit();
        cells.shrink_to_fit();
        points.compact();
    }
    std::size_t bytes() const {
        return points.bytes() + grids.capacity()*sizeof(Grid)+cells.capacity()*sizeof(Cell);
    }
    Hit nearest(Point q,Count* c=nullptr) const {
        validate(q);
        Hit h;
        if (!grids.empty()) {
            if (c) visit<true>(0,q,h,c); else visit<false>(0,q,h,nullptr);
        }
        return h;
    }
};
} // namespace xnn
