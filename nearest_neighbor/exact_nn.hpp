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
#if defined(__AVX2__) || (defined(__AVX512F__) && defined(__AVX512VL__))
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
inline void prefetch(const void *p) {
#if defined(__GNUC__) || defined(__clang__)
    __builtin_prefetch(p,0,3);
#else
    (void)p;
#endif
}
struct Count {
    u64 fallback = 0;    // atlas lookups requiring the full traversal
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
#ifndef XNN_RAW_TYPES_ONLY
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
#if (defined(__AVX512F__) && defined(__AVX512VL__))
        return "AVX512F+VL";
#elif defined(__AVX2__)
        return "AVX2";
#else
        return "scalar";
#endif
    }
    std::size_t bytes() const { return blocks.capacity() * sizeof(Block); }
    void prefetch_blocks(u32 offset,u32 n) const {
        for (u32 i=0;i<n;i+=8) {
            const auto *p=&blocks[offset+i/8];
            prefetch(p); prefetch(&p->z[0]);
        }
    }
    Site site(u32 offset, u32 i) const {
        const auto& b=blocks[offset+i/8];
        const u32 j=i%8;
        return {{b.x[j],b.y[j],b.z[j]},b.id[j]};
    }
    u32 append(const Site* p, u32 n) {
        if (blocks.size() + (u64(n)+7)/8 > none)
            throw std::length_error("too many SIMD packets");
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
#if (defined(__AVX512F__) && defined(__AVX512VL__))
        const auto dx = _mm256_set1_epi32(q.x), dy = _mm256_set1_epi32(q.y), dz = _mm256_set1_epi32(q.z);
        auto term = [] (const i32* p, __m256i v) {
            auto w = _mm512_maskz_cvtepi32_epi64(0xff,_mm256_sub_epi32(_mm256_load_si256(
                            reinterpret_cast<const __m256i*>(p)),v));
            return _mm512_maskz_mul_epi32(0xff,w,w);
        };
        auto minima=_mm512_set1_epi64(h.d2);
        auto winners=_mm256_set1_epi32(std::bit_cast<i32>(h.id));
        for (u32 i=0; i<n; i+=8,++b) {
            auto d = _mm512_add_epi64(_mm512_add_epi64(term(b->x,dx),term(b->y,dy)),term(b->z,dz));
            auto ids = _mm256_load_si256(reinterpret_cast<const __m256i*>(b->id));
            const auto lt=_mm512_cmp_epi64_mask(d,minima,_MM_CMPINT_LT);
            const auto eq=_mm512_cmpeq_epi64_mask(d,minima);
            const auto better=lt|(eq&_mm256_cmplt_epu32_mask(ids,winners));
            winners=_mm256_mask_mov_epi32(winners,better,ids);
            minima=_mm512_mask_min_epi64(minima,0xff,minima,d);
        }
        const auto m=_mm512_reduce_min_epi64(minima);
        const unsigned same=_mm512_cmpeq_epi64_mask(minima,_mm512_set1_epi64(m));
        alignas(32) u32 win[8];
        _mm256_store_si256(reinterpret_cast<__m256i*>(win),winners);
        for(unsigned mask=same; mask; mask&=mask-1) h.offer(m,win[std::countr_zero(mask)]);
#elif defined(__AVX2__)
        const auto dx = _mm256_set1_epi32(q.x), dy = _mm256_set1_epi32(q.y), dz = _mm256_set1_epi32(q.z);
        auto sub = [] (const i32* p, __m256i v) {
            return _mm256_sub_epi32(_mm256_load_si256(reinterpret_cast<const __m256i*>(p)),v);
        };
        auto sum = [] (__m256i x, __m256i y, __m256i z) {
            return _mm256_add_epi64(_mm256_add_epi64(_mm256_mul_epi32(x,x),_mm256_mul_epi32(y,y)),
                                   _mm256_mul_epi32(z,z));
        };
        // IDs widen to nonnegative signed 64-bit lanes. Keep separate
        // even/odd minima, then reduce four pairs without scalar scatters.
        struct Pairs { __m256i d2,id; };
        auto pick=[](Pairs a,Pairs b) {
            const auto lt=_mm256_cmpgt_epi64(a.d2,b.d2);
            const auto eq=_mm256_cmpeq_epi64(a.d2,b.d2);
            const auto lower=_mm256_cmpgt_epi64(a.id,b.id);
            const auto better=_mm256_or_si256(lt,_mm256_and_si256(eq,lower));
            return Pairs{_mm256_blendv_epi8(a.d2,b.d2,better),_mm256_blendv_epi8(a.id,b.id,better)};
        };
        Pairs evens{},odds{};
        if (!n) return;
        for (u32 i=0; i<n; i+=8,++b) {
            const auto x=sub(b->x,dx),y=sub(b->y,dy),z=sub(b->z,dz);
            const auto ids=_mm256_load_si256(reinterpret_cast<const __m256i*>(b->id));
            const Pairs e{sum(x,y,z),_mm256_and_si256(ids,_mm256_set1_epi64x(0xffffffffLL))};
            const Pairs o{sum(_mm256_srli_epi64(x,32),_mm256_srli_epi64(y,32),_mm256_srli_epi64(z,32)),
                          _mm256_srli_epi64(ids,32)};
            evens=i?pick(evens,e):e;
            odds=i?pick(odds,o):o;
        }
        auto m=pick(evens,odds);
        m=pick(m,{_mm256_permute4x64_epi64(m.d2,0x4e),_mm256_permute4x64_epi64(m.id,0x4e)});
        m=pick(m,{_mm256_permute4x64_epi64(m.d2,0xb1),_mm256_permute4x64_epi64(m.id,0xb1)});
        h.offer(_mm256_extract_epi64(m.d2,0),u32(_mm256_extract_epi64(m.id,0)));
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
    u32 common_depth=0;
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
        // Minimum leaf depth: the smallest d for which floor(n/2^d)
        // is at most bucket. Use wide arithmetic even for UINT32_MAX.
        common_depth=std::bit_width(u32(p.size()/(u64(bucket)+1)));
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
    // Median splits have at most 29 ancestors given the size limit.
    // No root-to-near path incurs a split-box distance. Interleave the
    // first common levels, then resume conventional exact backtracking.
    void nearest_many(const Point* queries, std::size_t n, Hit* out) const {
        if (nodes.empty()) {
            for(std::size_t i=0;i<n;++i) { validate(queries[i]); out[i]=Hit{}; }
            return;
        }
        struct Deferred { i64 d2; u32 far,axis; };
        constexpr u32 chunk=8;
        Deferred path[chunk][30];
        std::size_t begin=0;
        for (;begin+chunk<=n;begin+=chunk) {
            const auto *q=queries+begin;
            i32 xyz[chunk][3];
            u32 pos[chunk]{};
            for(u32 i=0;i<chunk;++i) {
                validate(q[i]);
                xyz[i][0]=q[i].x; xyz[i][1]=q[i].y; xyz[i][2]=q[i].z;
            }
            for(u32 depth=0;depth<common_depth;++depth) {
                for(u32 i=0;i<chunk;++i) {
                    const auto t=nodes[pos[i]];
                    const i64 dx=i64(xyz[i][t.axis])-t.plane;
                    const u32 left=pos[i]+1;
                    pos[i]=dx>=0?t.other:left;
                    path[i][depth]={square(dx),dx>=0?left:t.other,t.axis};
                }
            }
            for(u32 i=0;i<chunk;++i) {
                const auto leaf=nodes[pos[i]];
                if (leaf.size) points.prefetch_blocks(leaf.other,leaf.size);
            }
            for (u32 i=0;i<chunk;++i) {
                Hit h;
                i64 axes[3]{};
                visit<false>(pos[i],q[i],0,axes,h,nullptr);
                for(u32 d=common_depth;d;) {
                    const auto t=path[i][--d];
                    if(t.d2<=h.d2) {
                        axes[t.axis]=t.d2;
                        visit<false>(t.far,q[i],t.d2,axes,h,nullptr);
                        axes[t.axis]=0;
                    }
                }
                out[begin+i]=h;
            }
        }
        for(;begin<n;++begin) out[begin]=nearest(queries[begin]);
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
    bool refine_ = true;
    std::vector<Grid> grids;
    std::vector<Cell> cells;
    detail::Packed points;
    
    struct AtlasCell { i64 cutoff=0; u32 offset=0, n=0; };
    std::vector<AtlasCell> atlas;
    detail::Packed cache;
    struct Pool {
        static constexpr u32 limit=48;
        struct Item { detail::Site s; i64 d2; };
        Point low,hi;
        i64 radius, cutoff;
        std::array<Item,limit*3> pool;
        u32 size=0;
        // Discarded sites all have box distance >= cutoff. On equality
        // we fall back: an omitted original ID might win the tie.
        void prune() {
            if (size<=limit) return;
            auto middle=pool.begin()+limit;
            std::nth_element(pool.begin(),middle,pool.begin()+size,
                [](const Item& a,const Item& b) {
                    return a.d2 < b.d2 || (a.d2 == b.d2 && a.s.id < b.s.id);
                });
            cutoff=std::min(cutoff,middle->d2);
            size=limit;
        }
        void offer(Point p, u32 id) {
            auto gap=[](i32 a,i32 v,i32 b){return std::max({a-v,v-b,0});};
            const i64 d=square(gap(low.x,p.x,hi.x))+square(gap(low.y,p.y,hi.y))+
                        square(gap(low.z,p.z,hi.z));
            if (d>=cutoff) return;
            pool[size++]={{p,id},d};
            if (size==pool.size()) prune();
        }
    };
    // Visit implicitly indexed cell intervals globally, including points in
    // adjacent coarser/finer directories. The root covers all input points.
    bool collect(u32 node,Pool& pool,unsigned& budget) const {
        const auto& g=grids[node];
        u32 start[3],stop[3];
        for(int d=0;d<3;++d) {
            start[d]=g.locate(d,i32(pool.low.axis(d)-pool.radius));
            stop[d]=g.locate(d,i32(pool.hi.axis(d)+pool.radius));
        }
        for (u32 z=start[2]; z<=stop[2]; ++z)
            for (u32 y=start[1]; y<=stop[1]; ++y) {
                const u32 row=g.offset+g.dim[0]*(y+g.dim[1]*z);
                for(u32 x=start[0]; x<=stop[0]; ++x) {
                    if (!budget) return false;
                    --budget;
                    const auto t=cells[row+x];
                    if (t.n==none) {
                        if (!collect(t.offset,pool,budget)) return false;
                    } else {
                        for (u32 i=0;i<t.n;++i) {
                            if (!budget) return false;
                            --budget;
                            auto s=points.site(t.offset,i);
                            pool.offer(s.p,s.id);
                        }
                    }
                }
            }
        return true;
    }
    void compile_atlas() {
        atlas.resize(cells.size());
        for(const Grid& g:grids) {
            const auto nx=g.dim[0],ny=g.dim[1],nz=g.dim[2];
            for(u32 i=0;i<nx*ny*nz;++i) {
                const auto cell=cells[g.offset+i];
                if (cell.n==none) { atlas[g.offset+i]={0,cell.offset,none}; continue; }
                const auto x=i%nx,y=(i/nx)%ny,z=i/(nx*ny);
                Point lo{i32(i64(g.lo[0])+x*g.step),i32(i64(g.lo[1])+y*g.step),
                         i32(i64(g.lo[2])+z*g.step)};
                auto max_axis=[&](i32 a){return i32(std::min<i64>(upper,i64(a)+g.step-1));};
                Point hi{max_axis(lo.x),max_axis(lo.y),max_axis(lo.z)};
                if (lo.x>upper || lo.y>upper || lo.z>upper) continue;
                Pool pool;
                pool.low=lo; pool.hi=hi;
                pool.radius=std::min<i64>(i64(g.step)*(cell.n<=1?2:1),i64(1)<<29);
                pool.cutoff=square(pool.radius)+1;
                unsigned budget=2048;
                if (!collect(0,pool,budget)) continue;
                pool.prune();
                if (!pool.size || pool.cutoff<=0) continue;
                std::array<detail::Site,Pool::limit> p;
                std::array<Point,9> witnesses;
                unsigned nw=0;
                const Point ctr{lo.x+(hi.x-lo.x)/2,lo.y+(hi.y-lo.y)/2,lo.z+(hi.z-lo.z)/2};
                for(unsigned mask=0;mask<9;++mask) {
                    Point c=mask==8?ctr:Point{mask&1?hi.x:lo.x,mask&2?hi.y:lo.y,mask&4?hi.z:lo.z};
                    Hit h;
                    for (u32 j=0;j<pool.size;++j) h.offer(squared(c,pool.pool[j].s.p),j);
                    auto w=pool.pool[h.id].s.p;
                    if(std::find(witnesses.begin(),witnesses.begin()+nw,w)==witnesses.begin()+nw)
                        witnesses[nw++]=w;
                }
                u32 keep=0;
                for (u32 j=0;j<pool.size;++j) {
                    const auto u=pool.pool[j].s.p;
                    bool skip=false;
                    for(unsigned k=0;k<nw;++k) {
                        const auto w=witnesses[k];
                        // The squared distance difference is affine; this
                        // corner minimizes ||q-u||² - ||q-w||² on the box.
                        Point c{u.x>w.x?hi.x:lo.x,u.y>w.y?hi.y:lo.y,u.z>w.z?hi.z:lo.z};
                        if(squared(u,c)>squared(w,c)) { skip=true; break; }
                    }
                    if(!skip) p[keep++]=pool.pool[j].s;
                }
                atlas[g.offset+i]={pool.cutoff,cache.append(p.data(),keep),keep};
            }
        }
        cache.compact();
    }

    // Casting negative deltas to unsigned makes them outside the
    // directory. The caller uses the exact clamped traversal on misses.
    u32 lookup(u32 node,Point q) const {
        const auto& g=grids[node];
        const u32 x=g.index(u32(q.x-g.lo[0]));
        const u32 y=g.index(u32(q.y-g.lo[1]));
        const u32 z=g.index(u32(q.z-g.lo[2]));
        if (x>=g.dim[0] || y>=g.dim[1] || z>=g.dim[2]) return none;
        return g.offset+x+g.dim[0]*(y+g.dim[1]*z);
    }
    template<bool Track>
    inline bool probe(Point q,Hit& h,Count* c) const {
        u32 node=0;
        for (;;) {
            if constexpr(Track) ++c->nodes;
            const u32 pos=lookup(node,q);
            if (pos==none) return false;
            const auto& a=atlas[pos];
            if (!a.n) return false;
            if(a.n!=none) {
                if constexpr(Track) ++c->cells;
                cache.scan<Track>(a.offset,a.n,q,h,c);
                return h.d2<a.cutoff;
            }
            node=a.offset;
        }
    }
    u32 fill(detail::Site* p, u32 count, unsigned load, bool certified,
             Point origin={}, u32 parent=0) {
        const auto b = detail::Bounds(p,p+count);
        const auto widest = b.widest();
        const u32 span = parent?parent:u32(b.hi[widest] - b.lo[widest] + 1);
        const u32 side = std::max(2u,static_cast<u32>(std::ceil(std::cbrt(double(count)/load))));
        Grid g{};
        g.step = (span+side-1)/side;
        g.inv = ((1ull<<32)+g.step-1)/g.step;
        u32 num=1;
        for (int d=0;d<3;++d) {
            g.lo[d] = parent?origin.axis(d):b.lo[d];
            g.dim[d] = ((parent?parent-1:u32(b.hi[d]-b.lo[d]))+g.step)/g.step;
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
            if (refine_ && n>(certified?12:64) && g.step>1) {
                Point child {i32(i64(g.lo[0])+i%g.dim[0]*g.step),
                             i32(i64(g.lo[1])+i/g.dim[0]%g.dim[1]*g.step),
                             i32(i64(g.lo[2])+i/g.dim[0]/g.dim[1]*g.step)};
                target={fill(first,n,load,certified,child,certified?g.step:0),none};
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
    explicit FacetGrid(const std::vector<Point>& data, unsigned load=8, bool certified=false, bool refine=true)
        : refine_(refine) {
        if (!load || load>64) throw std::invalid_argument("load outside [1,64]");
        auto p=detail::sites(data);
        if (!p.empty()) fill(p.data(),static_cast<u32>(p.size()),load,certified);
        grids.shrink_to_fit();
        cells.shrink_to_fit();
        points.compact();
        if(certified) compile_atlas();
    }
    std::size_t bytes() const {
        return points.bytes()+cache.bytes()+atlas.capacity()*sizeof(AtlasCell)+grids.capacity()*sizeof(Grid)+cells.capacity()*sizeof(Cell);
    }
    Hit nearest(Point q,Count* c=nullptr) const {
        validate(q);
        Hit h;
        if (!grids.empty()) {
            if(!atlas.empty() && (c?probe<true>(q,h,c):probe<false>(q,h,nullptr))) return h;
            if(c && !atlas.empty()) ++c->fallback;
            if (c) visit<true>(0,q,h,c); else visit<false>(0,q,h,nullptr);
        }
        return h;
    }

    // Software pipeline: retire all queries with unchanged input/output order.
    // Location and cache-line fetches for independent points can overlap.
    void nearest_many(const Point* queries, std::size_t n, Hit* out) const {
        if (atlas.empty()) {
            for (std::size_t i=0;i<n;++i) out[i]=nearest(queries[i]);
            return;
        }
        constexpr unsigned chunk=32;
        std::array<u32,chunk> pos;
        std::array<u32,chunk> pending;
        std::array<AtlasCell,chunk> ready;
        for(std::size_t begin=0; begin<n; begin+=chunk) {
            const auto count=static_cast<u32>(std::min<std::size_t>(n-begin,chunk));
            const auto* batch=queries+begin;
            for(u32 i=0;i<count;++i) {
                validate(batch[i]);
                pos[i]=lookup(0,batch[i]);
                if(pos[i]!=none) prefetch(&atlas[pos[i]]);
            }
            unsigned todo=count;
            bool first=true;
            while(todo) {
                unsigned next=0;
                for(unsigned j=0;j<todo;++j) {
                    const u32 i=first?j:pending[j];
                    const auto a=(pos[i]==none)?AtlasCell{}:atlas[pos[i]];
                    if (a.n==none) {
                        pos[i]=lookup(a.offset,batch[i]);
                        if (pos[i]!=none) prefetch(&atlas[pos[i]]);
                        pending[next++]=i;
                    } else {
                        ready[i]=a;
                        if (a.n) cache.prefetch_blocks(a.offset,a.n);
                    }
                }
                first=false;
                todo=next;
            }
            for(u32 i=0;i<count;++i) {
                const auto a=ready[i];
                Hit h;
                if(a.n) cache.scan<false>(a.offset,a.n,batch[i],h,nullptr);
                if(h.d2>=a.cutoff) visit<false>(0,batch[i],h,nullptr);
                out[begin+i]=h;
            }
        }
    }
};
#endif // XNN_RAW_TYPES_ONLY
} // namespace xnn
