#pragma once
#include "one_shot.hpp"
#include <memory>
#include <optional>
#include <type_traits>
namespace xnn::stream {
// Cheap adaptive index for promotion from a sequence of online queries.
class Compact {
    using Site=detail::Site;
    struct Cell { u32 offset=0,n=0; };
    struct Grid {
        i32 lo[3];
        u32 dim[3],offset,step,shift;
        u32 locate(unsigned d,i32 x) const {
            return std::min(dim[d]-1,u32(std::max(0,x-lo[d]))>>shift);
        }
        u32 position(Point p) const {
            const u32 x=u32(p.x-lo[0])>>shift,y=u32(p.y-lo[1])>>shift,z=u32(p.z-lo[2])>>shift;
            return x+dim[0]*(y+dim[1]*z);
        }
    };
    std::vector<Cell> cells;
    std::vector<Grid> grids;
    std::unique_ptr<Site[]> storage;
    u32 size=0;
    template<class Entry>
    u32 scatter(const Entry* data,u32 count,u32 off,u32 load,std::vector<Site>& scratch) {
        static constexpr bool root=std::is_same_v<Point,Entry>;
        auto point=[](Entry x) {
            if constexpr(root) return x;
            else return x.p;
        };
        Grid g{};
        i32 hi[3];
        for(int d=0;d<3;++d) hi[d]=g.lo[d]=point(data[0]).axis(d);
        for(u32 i=0;i<count;++i) {
            auto p=point(data[i]);
            if constexpr(root) validate(p);
            for(int d=0;d<3;++d) {
                hi[d]=std::max(hi[d],p.axis(d));
                g.lo[d]=std::min(g.lo[d],p.axis(d));
            }
        }
        u32 extent=0;
        for(int d=0;d<3;++d) extent=std::max(extent,u32(hi[d]-g.lo[d]));
        g.shift=extent?std::bit_width(extent)-1:0;
        const u32 budget=std::max(8u,count/load);
        u32 num=0;
        for(;;) {
            num=1;
            for(int d=0;d<3;++d) {
                g.dim[d]=1+(u32(hi[d]-g.lo[d])>>g.shift);
                num*=g.dim[d];
            }
            if(!g.shift || num>=budget) break;
            --g.shift;
        }
        if(cells.size()+u64(num)>none) throw std::length_error("compact grid too large");
        g.step=1u<<g.shift;
        g.offset=u32(cells.size());
        const auto index=u32(grids.size());
        grids.push_back(g);
        cells.resize(cells.size()+num);
        auto* bin=cells.data()+g.offset;
        for(u32 i=0;i<count;++i) ++bin[g.position(point(data[i]))].n;
        u32 end=off;
        for(u32 i=0;i<num;++i) {
            end+=bin[i].n;
            bin[i].offset=end;
        }
        for(u32 i=0;i<count;++i) {
            const auto p=point(data[i]);
            const auto pos=--bin[g.position(p)].offset;
            if constexpr(root) storage[pos]={p,i};
            else storage[pos]=data[i];
        }
        // Parent contents are now in storage. No further reference to the
        // incoming scratch pointer is made after the first recursive call.
        for(u32 i=0;i<num;++i) {
            auto& c=cells[g.offset+i];
            if(!g.shift && c.n>1) {
                auto first=storage.get()+c.offset;
                auto best=std::min_element(first,first+c.n,[](auto a,auto b){return a.id<b.id;});
                c.offset=u32(best-storage.get());
                c.n=1;
            } else if(c.n>64 && g.shift) {
                auto first=storage.get()+c.offset;
                scratch.assign(first,first+c.n);
                auto child=scatter(scratch.data(),c.n,c.offset,load,scratch);
                cells[g.offset+i]={child,none};
            }
        }
        return index;
    }
    template<bool Track>
    void scan(u32 pos,Point q,Hit& best,Count* c) const {
        if constexpr(Track) ++c->cells;
        const auto cell=cells[pos];
        if(!cell.n) return;
        if(cell.n==none) { visit<Track>(cell.offset,q,best,c); return; }
        if constexpr(Track) c->points+=cell.n;
        const auto* data=storage.get()+cell.offset;
#if defined(__AVX512F__)
        // Packed 16-byte XYZ+ID records. A final incomplete SIMD block
        // may inspect other actual sites; they are globally eligible!
        // Seven valid trailing copies prevent any out-of-bounds load.
        if constexpr(Track) c->lanes+=(cell.n+7u)&~7u;
        using V=__m512i;
        const V x=_mm512_set1_epi32(q.x),y=_mm512_set1_epi32(q.y),z=_mm512_set1_epi32(q.z);
        auto order=[](int d) {
            V first=_mm512_setr_epi32(0,0,4,4,8,8,12,12,16,16,20,20,24,24,28,28);
            return _mm512_add_epi32(first,_mm512_set1_epi32(d));
        };
        V minima=_mm512_set1_epi64(best.d2);
        V winners=_mm512_set1_epi32(std::bit_cast<i32>(best.id));
        for(u32 i=0;i<cell.n;i+=8) {
            V a=_mm512_loadu_si512(data+i),b=_mm512_loadu_si512(data+i+4);
            auto term=[&](V index,V ref) {
                V delta=_mm512_sub_epi32(_mm512_permutex2var_epi32(a,index,b),ref);
                return _mm512_maskz_mul_epi32(0xff,delta,delta);
            };
            V d=_mm512_add_epi64(_mm512_add_epi64(term(order(0),x),term(order(1),y)),term(order(2),z));
            V ids=_mm512_permutex2var_epi32(a,order(3),b);
            auto lt=_mm512_cmplt_epi64_mask(d,minima);
            auto eq=_mm512_cmpeq_epi64_mask(d,minima);
            auto better=lt|(eq&_mm512_cmplt_epu64_mask(ids,winners));
            winners=_mm512_mask_mov_epi64(winners,better,ids);
            minima=_mm512_mask_min_epi64(minima,0xff,minima,d);
        }
        const auto d=_mm512_reduce_min_epi64(minima);
        unsigned mask=_mm512_cmpeq_epi64_mask(minima,_mm512_set1_epi64(d));
        auto ids=std::bit_cast<std::array<u64,8>>(winners);
        do {
            best.offer(d,u32(ids[std::countr_zero(mask)]));
            mask&=mask-1;
        } while(mask);
#else
        if constexpr(Track) c->lanes+=cell.n;
        for(u32 i=0;i<cell.n;++i) best.offer(squared(data[i].p,q),data[i].id);
#endif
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
    explicit Compact(const std::vector<Point>& input,u32 load=24) {
        static_assert(sizeof(Site)==16);
        if(input.size()>(1u<<29)) throw std::length_error("at most 2^29 sites");
        if(!load || load>64) throw std::invalid_argument("load outside 1..64");
        if(input.empty()) return;
        size=u32(input.size());
        storage=std::make_unique_for_overwrite<Site[]>(size+7);
        std::vector<Site> scratch;
        scatter(input.data(),size,0,load,scratch);
        for(u32 i=0;i<7;++i) storage[size+i]=storage[size-1];
    }
    Hit nearest(Point q,Count* c=nullptr) const {
        validate(q);
        Hit h;
        if(size) {
            if(c) visit<true>(0,q,h,c);
            else visit<false>(0,q,h,c);
        }
        return h;
    }
    void nearest_many(const Point* q,std::size_t n,Hit* out) const {
        if(!size) {
            for(std::size_t i=0;i<n;++i) out[i]=nearest(q[i]);
            return;
        }
        constexpr u32 chunk=32;
        std::array<u32,chunk> node,pending;
        for(std::size_t begin=0;begin<n;begin+=chunk) {
            const auto count=u32(std::min<std::size_t>(chunk,n-begin));
            auto stage=[&](u32 j,u32 grid) {
                const auto& g=grids[grid];
                const auto p=q[begin+j];
                const auto x=g.locate(0,p.x),y=g.locate(1,p.y),z=g.locate(2,p.z);
                const auto pos=g.offset+x+g.dim[0]*(y+g.dim[1]*z);
                node[j]=pos;
                prefetch(&cells[pos]);
            };
            for(u32 j=0;j<count;++j) {
                validate(q[begin+j]);
                stage(j,0);
                pending[j]=j;
            }
            // Descend home cells in lock step to overlap cache misses.
            // This is prefetch only: search below still visits every
            // intersecting neighbor, independently for each query.
            for(u32 todo=count;todo;) {
                u32 next=0;
                for(u32 k=0;k<todo;++k) {
                    auto j=pending[k];
                    auto cell=cells[node[j]];
                    if(cell.n==none) {
                        stage(j,cell.offset);
                        pending[next++]=j;
                    } else if(cell.n) {
                        prefetch(storage.get()+cell.offset);
                        prefetch(storage.get()+cell.offset+4);
                    }
                }
                todo=next;
            }
            for(u32 j=0;j<count;++j) {
                Hit h;
                visit<false>(0,q[begin+j],h,nullptr);
                out[begin+j]=h;
            }
        }
    }
    std::size_t bytes() const {
        return cells.capacity()*sizeof(Cell)+grids.capacity()*sizeof(Grid)+
               (size?size+7:0)*sizeof(Site);
    }
};

class Progressive {
    const std::vector<Point>& points;
    std::optional<Compact> index;
    u32 left;
public:
    explicit Progressive(const std::vector<Point>& p,u32 raw_calls=32):points(p),left(std::max(1u,raw_calls)) {}
    Progressive(const std::vector<Point>&&,u32=32)=delete;
    Hit nearest(Point q) {
        if(left) {
            const auto hit=stream::nearest(points,q);
            --left;
            return hit;
        }
        validate(q);
        if(!index) index.emplace(points);
        return index->nearest(q);
    }
    void nearest_many(const Point* q,std::size_t n,Hit* out) {
        std::size_t i=0;
        while(i<n && !index) {out[i]=nearest(q[i]);++i;}
        if(i<n) index->nearest_many(q+i,n-i,out+i);
    }
    std::size_t bytes() const {return index?index->bytes():0;}
    bool indexed() const {return index.has_value();}
};
} // namespace xnn::stream
