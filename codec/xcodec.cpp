// Gale: experimental video codec. Only C++20 and optional CPU intrinsics.
#include <algorithm>
#include <array>
#include <bit>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <streambuf>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <type_traits>
#include <memory>
#include <vector>
#if defined(__SSE2__) && !defined(XCODEC_PORTABLE)
#include <emmintrin.h>
#endif

#include "global_motion.h"

namespace gale {
using Byte = std::uint8_t;
using U32 = std::uint32_t;
using U64 = std::uint64_t;
using Bytes = std::vector<Byte>;
using std::min;
using std::max;
using std::clamp;
using std::array;

[[noreturn]] void fail(const char* message) { throw std::runtime_error(message); }
void require(bool condition, const char* message) { if (!condition) fail(message); }

U32 checksum(const Byte* data, size_t length) {
    static const auto table = [] {
        array<U32, 256> t{};
        for (U32 i = 0; i < 256; ++i) {
            U32 c = i;
            for (int j = 0; j < 8; ++j) c = (c >> 1) ^ (0xedb88320u & -(c & 1u));
            t[i] = c;
        }
        return t;
    }();
    U32 crc = ~U32{};
    for (size_t i = 0; i < length; ++i) crc = (crc >> 8) ^ table[(crc ^ data[i]) & 255];
    return ~crc;
}
void read_bytes(std::istream& in, Byte* p, size_t n) {
    if (!in.read(reinterpret_cast<char*>(p), n)) fail("truncated input");
}
void write_bytes(std::ostream& out, const Byte* p, size_t n) {
    if (!out.write(reinterpret_cast<const char*>(p), n)) fail("output write failed");
}
void put32(std::ostream& out, U32 n) {
    Byte b[] = {Byte(n), Byte(n >> 8), Byte(n >> 16), Byte(n >> 24)};
    write_bytes(out, b, 4);
}
U32 get32(std::istream& in) {
    Byte b[4];
    read_bytes(in, b, 4);
    return U32(b[0]) | U32(b[1]) << 8 | U32(b[2]) << 16 | U32(b[3]) << 24;
}

// Online additive probability model for selected residual bins. Each bit
// is predicted by a sum of signed integer log odds. Update active bins
// after each observed bit. The decoder follows the same integer-only
// trajectory, so this model costs no external data or floating point.
struct Blend {
    std::vector<int> weights;
    static int probability(int z) {
        // Positive z favors 1. The table returns P(0) in units of
        // 1/4096. Advance odds by 64132/65536, close to 2^(-1/32).
        static const auto table=[] {
            array<int,513> a{};
            U64 odds=1<<28;
            for(int i=0;i<=512;++i) {
                U64 den=(1<<28)+odds;
                a[i]=clamp(int((odds*4096+den/2)/den),2,2048);
                odds=(odds*64132+32768)>>16;
            }
            return a;
        }();
        int i=clamp((z+8)>>4,-512,512);
        return i>=0 ? table[i] : 4096-table[-i];
    }
    template<class IO> bool predict(IO& io,bool value,int type,
                    int plane,int a,int spatial,int temporal,int frac,
                    int group,int phase,int motion,int sign,int near,
                    int neighborhood,int agreeing,int edge, const array<int,8>& additions={}) {
        // Separate the exact and quantized symbol populations. Allocate
        // the second bank only for a bounded-error interior picture,
        // or for GAL10's three additional exact-magnitude prefix bins.
        if(weights.size()<=size_t(type)*16384) weights.resize((type<3?3:6)*16384);
        auto* w=weights.data()+16384*type;
        const int s=plane*12+a;
        // Each term occupies a disjoint bank within its symbol type.
        // Bounds: s < 24, group < 64, phase and both neighbor masks
        // < 16, edge < 8. The base indices stop at 12555; optional
        // GAL10 bins occupy 12600..16223, with 0 meaning absent.
        array<int,12> bins{
            s,
            64 + s*8+spatial,
            320 + s*8+temporal,
            576 + ((s*8+spatial)*8+temporal)*2+(frac>=2),
            4000 + s*4+frac,
            4200 + group*24+a+12*plane,
            5800 + (temporal*16+phase)*8+motion,
            6900 + ((temporal*8+motion)*4+frac)*2+sign,
            7500 + ((s*8+motion)*4+frac)*4+near,
            10600 + (neighborhood*8+temporal)*4+near,
            11200 + ((agreeing*8+temporal)*2+sign)*4+frac,
            12300 + (edge*8+motion)*4+frac
        };
        int z=0;
        for(int k:bins) z+=w[k];
        for(int k:additions) if(k) z+=w[k];
        int p=probability(z/768);
        bool bit=io.fixed(p,value);
        int error=p-(bit?0:4096);
        for(int k:bins) w[k]=clamp(w[k]+error,-4194304,4194304);
        for(int k:additions) if(k) w[k]=clamp(w[k]+error,-4194304,4194304);
        return bit;
    }
};

// A byte-normalized binary range coder. Contexts adapt across pictures.
struct Models {
    Blend blend;
    array<std::uint16_t, 32768> zero;
    Models() { zero.fill(2048); }
    void update(int index, bool bit) {
        int p = zero[index];
        zero[index] = bit ? p - ((p + 15) >> 5) : p + ((4096 - p + 15) >> 5);
    }
};
struct Writer {
    static constexpr bool encoding = true;
    Models& model;
    Bytes data;
    U64 low = 0;
    U32 range = 0xffffffffu;
    size_t run = 1;
    Byte pending = 0;
    explicit Writer(Models& m) : model(m) {}
    void flush_byte() {
        U32 a = U32(low);
        unsigned carry = unsigned(low >> 32);
        if (a < 0xff000000u || carry) {
            data.push_back(Byte(pending + carry));
            data.insert(data.end(), run - 1, Byte(255u + carry));
            pending = Byte(a >> 24);
            run = 0;
        }
        ++run;
        low = a << 8;
    }
    bool bit(int ctx, bool v) {
        bool b=fixed(model.zero[ctx],v);
        model.update(ctx,b);
        return b;
    }
    bool fixed(U32 p, bool v) {
        const U32 left = (range >> 12) * p;
        if (v) { low += left; range -= left; }
        else range = left;
        while (range < (1u << 24)) { range <<= 8; flush_byte(); }
        return v;
    }
    void finish(std::ostream& out) {
        for (int i = 0; i < 5; ++i) flush_byte();
        require(data.size() <= std::numeric_limits<U32>::max(), "frame too big");
        put32(out, U32(data.size()));
        put32(out, checksum(data.data(), data.size()));
        write_bytes(out, data.data(), data.size());
    }
};
struct Reader {
    static constexpr bool encoding = false;
    Models& model;
    Bytes data;
    U32 code = 0, range = 0xffffffffu;
    size_t cursor = 0;
    Byte next() {
        require(cursor < data.size(), "truncated frame");
        return data[cursor++];
    }
    Reader(Models& m, std::istream& in, size_t max_bytes) : model(m) {
        U32 n = get32(in), crc = get32(in);
        require(n >= 5 && n <= max_bytes, "bad frame size");
        data.resize(n);
        read_bytes(in, data.data(), n);
        require(checksum(data.data(), n) == crc, "frame CRC mismatch");
        require(next() == 0, "bad range state");
        for (int i = 0; i < 4; ++i) code = code << 8 | next();
    }
    bool bit(int ctx, bool) {
        bool b=fixed(model.zero[ctx],false);
        model.update(ctx,b);
        return b;
    }
    bool fixed(U32 p, bool) {
        const U32 left = (range >> 12) * p;
        bool v = code >= left;
        if (v) { code -= left; range -= left; }
        else range = left;
        while (range < (1u << 24)) { range <<= 8; code = code << 8 | next(); }
        return v;
    }
    void copy_packet(std::ostream& out) const {
        put32(out,U32(data.size()));
        put32(out,checksum(data.data(),data.size()));
        write_bytes(out,data.data(),data.size());
    }
    void finish() const { require(cursor == data.size(), "extra frame data"); }
};

// Signed magnitude coding, with a short unary head and a binary suffix.
template<class IO> int magnitude(IO& io, int ctx, int value) {
    int bits = 0;
    while (io.bit(ctx + min(bits, 6), value >= (2 << bits))) {
        if (++bits > 15) fail("invalid magnitude");
    }
    int v = 1;
    for (int b = bits - 1; b >= 0; --b)
        v = 2 * v + io.bit(ctx + 7 + min(b, 3), (value >> b) & 1);
    return v;
}
template<class IO> int sign(IO& io, int ctx, int mag, int value) {
    return io.bit(ctx, value < 0) ? -mag : mag;
}
struct Plane {
    int w = 0, h = 0, stride = 0;
    Bytes pixels;
    Plane() = default;
    Plane(int x, int y) : w(x), h(y), stride((x + 15) & ~15),
                          pixels(size_t(stride) * ((y + 15) & ~15)) {}
    Byte* row(int y) { return pixels.data() + size_t(stride) * y; }
    const Byte* row(int y) const { return pixels.data() + size_t(stride) * y; }
    Byte sample(int x, int y) const { return row(clamp(y, 0, h - 1))[clamp(x, 0, w - 1)]; }
    void read(std::istream& in) {
        for (int y = 0; y < h; ++y) {
            read_bytes(in, row(y), w);
            std::fill(row(y) + w, row(y) + stride, row(y)[w - 1]);
        }
        for (int y = h; y < ((h + 15) & ~15); ++y)
            std::memcpy(row(y), row(h - 1), stride);
    }
    void write(std::ostream& out) const {
        for (int y = 0; y < h; ++y) write_bytes(out, row(y), w);
    }
};
struct Picture {
    array<Plane, 3> p;
    Picture(int w, int h) : p{Plane(w,h), Plane(w/2,h/2), Plane(w/2,h/2)} {}
    void read(std::istream& in) { for (auto& plane : p) plane.read(in); }
    void write(std::ostream& out) const { for (auto& plane : p) plane.write(out); }
};

struct Vec {
    int x = 0, y = 0; // half-luma-sample units
    Vec operator+(Vec b) const { return {x + b.x, y + b.y}; }
    Vec operator-(Vec b) const { return {x - b.x, y - b.y}; }
    bool operator==(Vec b) const { return x == b.x && y == b.y; }
};
using Block = array<Byte, 16 * 16>;
int median(int a, int b, int c) { return max(min(a,b), min(max(a,b), c)); }
Vec med(Vec a, Vec b, Vec c) { return {median(a.x,b.x,c.x), median(a.y,b.y,c.y)}; }
int signed_div(int v, int d) { return (v < 0 ? v - d / 2 : v + d / 2) / d; }
Vec temporal(Vec v, int num, int den) {
    return {signed_div(v.x * num, den), signed_div(v.y * num, den)};
}
int sad16(const Byte* a, int aw, const Byte* b, int bw) {
#if defined(__SSE2__) && !defined(XCODEC_PORTABLE)
    auto acc = _mm_setzero_si128();
    for (int r = 0; r < 16; ++r) {
        auto x = _mm_loadu_si128(reinterpret_cast<const __m128i*>(a + r * aw));
        auto y = _mm_loadu_si128(reinterpret_cast<const __m128i*>(b + r * bw));
        acc = _mm_add_epi64(acc, _mm_sad_epu8(x, y));
    }
    return _mm_cvtsi128_si32(acc) + _mm_cvtsi128_si32(_mm_srli_si128(acc,8));
#else
    int sum = 0;
    for (int y = 0; y < 16; ++y)
        for (int x = 0; x < 16; ++x) sum += std::abs(int(a[y * aw + x]) - b[y * bw + x]);
    return sum;
#endif
}

template<int N> void predict(Block& b, const Plane& ref, int x, int y, Vec mv) {
    constexpr int sh = N == 16 ? 1 : 2, d = 1 << sh;
    const int ox = x + (mv.x >> sh), oy = y + (mv.y >> sh);
    const int fx = mv.x & (d-1), fy = mv.y & (d-1);
    if (ox >= 0 && oy >= 0 && ox + N < ref.w && oy + N < ref.h) {
        for (int r = 0; r < N; ++r) {
            const auto* a = ref.row(oy + r) + ox;
            auto* dst = b.data() + r * 16;
            const auto* t = a + ref.stride;
            if (!fx && !fy) std::memcpy(dst, a, N);
            else for (int k = 0; k < N; ++k) {
                const int top = (d - fx) * a[k] + fx * a[k + 1];
                const int bot = (d - fx) * t[k] + fx * t[k + 1];
                dst[k] = Byte(((d - fy) * top + fy * bot + d*d/2) >> (2 * sh));
            }
        }
    } else {
        for (int r = 0; r < N; ++r) for (int k = 0; k < N; ++k) {
            const int xx = ox + k, yy = oy + r;
            const int top = (d-fx)*ref.sample(xx,yy) + fx*ref.sample(xx+1,yy);
            const int bot = (d-fx)*ref.sample(xx,yy+1) + fx*ref.sample(xx+1,yy+1);
            b[r*16+k] = Byte(((d-fy)*top + fy*bot + d*d/2) >> (2*sh));
        }
    }
}

template<int N> void intra(Block& b, const Plane& plane, int x, int y, int mode) {
    int dc = 0;
    array<int,N> above{}, left{};
    for (int i = 0; i < N; ++i) {
        above[i] = y ? plane.row(y - 1)[x + i] : 128;
        left[i] = x ? plane.row(y+i)[x - 1] : 128;
        dc += above[i] + left[i];
    }
    dc = (dc + N) / (2 * N);
    const int corner = x && y ? plane.row(y - 1)[x - 1] : 128;
    if (mode<0) {
        // Eight optional directional / planar predictions from causal
        // reference samples. A negative angle crosses the top-left corner.
        constexpr int slopes[7]={-4,-2,-1,1,2,4,-2};
        const int id=-1-mode;
        auto get=[&](int z,bool vertical) {
            if (z==-1) return corner;
            if (z<0) {z=-2-z; vertical=!vertical;}
            if (vertical) {
                if (z<N) return above[z];
                return y ? int(plane.row(y-1)[min(x+z,plane.w-1)]) : 128;
            }
            return left[min(z,N-1)];
        };
        for(int r=0;r<N;++r) for (int k=0;k<N;++k) {
            int value;
            if (id==7) {
                const int ua=(N-r-1)*above[k]+(r+1)*left[N-1];
                const int ub=(N-k-1)*left[r]+(k+1)*above[N-1];
                value=(ua+ub+N)/(2*N);
            } else {
                const bool vertical=id<6;
                int t=vertical?k*4+(r+1)*slopes[id]:r*4+(k+1)*slopes[id];
                int u=t>>2, v=t&3;
                value=((4-v)*get(u,vertical)+v*get(u+1,vertical)+2)>>2;
            }
            b[r*16+k]=Byte(value);
        }
        return;
    }
    for (int r = 0; r < N; ++r) for (int k = 0; k < N; ++k) {
        int v = dc;
        if (mode == 1) v = above[k];
        if (mode == 2) v = left[r];
        if (mode == 3) v = clamp(above[k] + left[r] - corner, 0, 255);
        if (mode == 4) v = (above[k] + left[r] + 1) / 2;
        b[r*16+k] = Byte(v);
    }
}

struct Motion {
    int mode = 0; // negative angular, 0..4 spatial, 5 earlier, 6 later, 7 mixed
    Vec a, b;
};
template<int N> void projection(Block& dst, const Plane& cur, int x, int y,
                               const Picture* prev, const Picture* next, int plane,
                               const Motion& m) {
    if (m.mode < 5) return intra<N>(dst, cur, x, y, m.mode);
    if (m.mode != 6) predict<N>(dst, prev->p[plane], x,y,m.a);
    if (m.mode == 6) predict<N>(dst, next->p[plane], x,y,m.b);
    if (m.mode == 7) {
        Block back;
        predict<N>(back, next->p[plane], x,y,m.b);
        for (int r = 0; r < N; ++r) for (int k = 0; k < N; ++k)
            dst[r*16+k] = Byte((dst[r*16+k] + back[r*16+k] + 1) >> 1);
    }
}

int mv_penalty(Vec mv) {
    if (mv == Vec{}) return 0;
    return 2 + 2 * (int(std::bit_width(unsigned(std::abs(mv.x)))) +
                    int(std::bit_width(unsigned(std::abs(mv.y)))));
}
struct Estimate { Vec mv{}; int score = 1 << 30; };

Estimate search(const Plane& src, const Plane& ref, int x, int y, Vec pred, Vec global, int q, const Vec* extra=nullptr) {
    const auto* input = src.row(y) + x;
    Estimate best;
    auto check = [&](Vec v) {
        if (best.mv == v && best.score < (1 << 30)) return;
        if (std::abs(v.x) > 4096 || std::abs(v.y) > 4096) return;
        int a = x + (v.x >> 1), b = y + (v.y >> 1);
        if (a < -15 || b < -15 || a >= ref.w || b >= ref.h) return;
        int sad;
        if (((v.x | v.y) & 1) == 0 && a >= 0 && b >= 0 && a+16 <= ref.w && b+16 <= ref.h)
            sad = sad16(input, src.stride, ref.row(b) + a, ref.stride);
        else {
            Block dst;
            predict<16>(dst, ref, x, y, v);
            sad = sad16(input, src.stride, dst.data(), 16);
        }
        const int score = sad + mv_penalty(v - pred) * q;
        if (score < best.score) best = {v, score};
    };
    check(pred);
    if (extra) check(*extra);
    check(global);
    check({});
    if (best.score < 8 * q) return best;
    Vec base = best.mv;
    check({base.x & ~1, base.y & ~1});
    for (int step : {8,4,2,1}) {
        for (int i = 0; i < 2; ++i) {
            base = best.mv;
            if (step > 1) base = {base.x & ~1,base.y & ~1};
            check({base.x-step,base.y}); check({base.x+step,base.y});
            check({base.x,base.y-step}); check({base.x,base.y+step});
            if (best.mv == base) break;
        }
    }
    return best;
}
// Propagate 16x16 search seeds down an encoder-only pyramid.
// Use coarse luma blocks to bridge large object motion and parallax; the
// signalled vectors still use the original spatial median prediction.
struct Seeds {
    int cols=0;
    std::vector<Vec> mv;
    Vec get(int x,int y) const {
        return cols ? mv[(y/32)*cols + x/32] : Vec{};
    }
    static Plane shrink(const Plane& p) {
        Plane r((p.w+1)/2,(p.h+1)/2);
        for (int y=0;y<r.h;++y) {
            auto* dst=r.row(y);
            const auto* a=p.row(y*2);
            const auto* b=p.row(min(y*2+1,p.h-1));
            for(int x=0;x<r.w;++x) {
                const int z=2*x,k=min(z+1,p.w-1);
                dst[x]=Byte((a[z]+b[z]+a[k]+b[k]+2)>>2);
            }
            std::fill(dst+r.w,dst+r.stride,dst[r.w-1]);
        }
        for (int y=r.h;y<((r.h+15)&~15);++y)
            std::memcpy(r.row(y),r.row(r.h-1),r.stride);
        return r;
    }
    void fit(const Plane& src, const Plane& ref, Vec global, int depth=3) {
        if (!depth || min(src.w,src.h)<32) return;
        Plane a=shrink(src), b=shrink(ref);
        Seeds parent;
        Vec g=temporal(global,1,2);
        parent.fit(a,b,g,depth-1);
        cols=(a.w+15)/16;
        mv.reserve(size_t(cols)*((a.h+15)/16));
        for (int y=0;y<a.h;y+=16)
            for (int x=0;x<a.w;x+=16) {
                Vec p=parent.cols ? parent.get(x,y) : g;
                Vec h=x?mv.back():g;
                Vec v=search(a,b,x,y,p,g,2,&h).mv;
                mv.push_back(v+v);
            }
    }
};

Motion select_motion(const Plane& src, const Plane& dst, const Picture* a, const Picture* b,
                     int x, int y, Motion pred, Motion global, int q, int da, int db) {
    Motion choice;
    int best = 1 << 30;
    const auto* pixels = src.row(y) + x;
    auto score = [&](Motion m, int bits) {
        Block p;
        projection<16>(p, dst, x,y,a,b,0,m);
        int c = sad16(pixels,src.stride,p.data(),16) + bits*q;
        if (c < best) { choice = m; best = c; }
    };
    if (a) {
        auto f = search(src, a->p[0],x,y,pred.a,global.a,q);
        best = f.score;
        choice = {5,f.mv,{}};
        if (b) {
            auto g = search(src,b->p[0],x,y,pred.b,global.b,q);
            if (g.score < best) { best = g.score; choice = {6,{},g.mv}; }
            auto mix = [&](Vec va, Vec vb) {
                Vec sym = temporal(va,-db,da);
                score({7,va,vb}, mv_penalty(va - pred.a) +
                                  min(mv_penalty(vb - sym), mv_penalty(vb - pred.b)));
            };
            mix(f.mv,g.mv);
            mix(f.mv,temporal(f.mv,-db,da));
            mix(temporal(g.mv,-da,db),g.mv);
            mix(pred.a,pred.b);
        }
        if (best <= q*50) return choice;
    }
    for (int mode = 0; mode < 5; ++mode) score({mode,{},{}}, a ? 5 : 1);
    return choice;
}

template<class IO> Vec vector_code(IO& io, int ctx, Vec pred, Vec v) {
    const Vec delta = v - pred;
    if (!io.bit(ctx, delta != Vec{})) return pred;
    auto axis = [&](int base, int d, bool definite) {
        if (!definite && !io.bit(base, d != 0)) return 0;
        return sign(io,base+12,magnitude(io,base+1,std::abs(d)),d);
    };
    int dx = axis(ctx+1,delta.x,false);
    int dy = axis(ctx+14,delta.y,dx == 0);
    require(std::abs(pred.x + dx) <= 12288 && std::abs(pred.y + dy) <= 12288,
            "motion vector out of range");
    return pred + Vec{dx,dy};
}
// GAL5: condition both the mode and vector entropy models on decoded
// neighbours. Flat fields and boundaries have different residual priors.
struct MotionPrior {
    int intra=0, mix=0, later=0, mirror=0, first=0, second=0;
    static MotionPrior derive(Motion l,Motion u,Motion r,int type,int near,bool pair) {
        auto spread=[](Vec a,Vec b,Vec c) {
            auto dist=[](Vec x,Vec y){return std::abs(x.x-y.x)+std::abs(x.y-y.y);};
            const int d=dist(a,b)+dist(a,c)+dist(b,c);
            return !d ? 0 : (d<=4 ? 1 : (d<=16 ? 2 : 3));
        };
        const int f=spread(l.a,u.a,r.a), b=spread(l.b,u.b,r.b);
        const int busy=(near>0);
        int m=(l.mode==7)+(u.mode==7), n=(l.mode==6)+(u.mode==6);
        return {4096+type+3*busy+6*pair, 4112+m+3*busy+6*(f+b>0),
                4128+n+3*busy, 4136+(b>0)+2*(f>b),
                4160+32*(f+4*busy+8*pair), 4672+32*(b+4*busy)};
    }
};
template<class IO> Motion motion_code(IO& io, Motion pred, Motion m, bool a, bool b,
                                     int da, int db, int type, MotionPrior p={}) {
    if (!a || io.bit(p.intra?p.intra:1 + type, m.mode < 5)) {
        int mode = 0;
        while (mode < 4 && io.bit(8 + mode + 4 * int(a), m.mode < 0 || m.mode > mode)) ++mode;
        if (mode==4 && p.intra && io.bit(5300+int(a),m.mode<0)) {
            int n=1;
            for (int k=2;k>=0;--k) n=n*2+io.bit(5310+n,((-1-m.mode)>>k)&1);
            mode=7-n;
        }
        return {mode,{},{}};
    }
    if (!b) m.mode = 5;
    else if (io.bit(p.mix?p.mix:24 + type,m.mode == 7)) m.mode = 7;
    else m.mode = 5 + io.bit(p.later?p.later:33 + type,m.mode == 6);
    if (m.mode != 6) m.a = vector_code(io, p.first?p.first:(b ? 70 : 40), pred.a, m.a);
    if (m.mode == 7) {
        Vec mirror = temporal(m.a,-db,da);
        if (mirror != pred.b && io.bit(p.mirror?p.mirror:18, mv_penalty(m.b-mirror) <= mv_penalty(m.b-pred.b)))
            pred.b = mirror;
    }
    if (b && m.mode != 5) m.b = vector_code(io, p.second?p.second+256*(m.mode==7):(m.mode == 7 ? 100 : 130), pred.b, m.b);
    if (m.mode == 5 && b) m.b = temporal(m.a,-db,da);
    if (m.mode == 6) m.a = temporal(m.b,-da,db);
    return m;
}
// Orthonormal DCT-II, 12 fractional bits. Both directions retain four
// fractional bits in the coefficient representation for smaller Q steps.
constexpr int basis[8][8] = {
    {1448, 1448, 1448, 1448, 1448, 1448, 1448, 1448},
    {2009, 1703, 1138, 400, -400, -1138, -1703, -2009},
    {1892, 784, -784, -1892, -1892, -784, 784, 1892},
    {1703, -400, -2009, -1138, 1138, 2009, 400, -1703},
    {1448, -1448, -1448, 1448, 1448, -1448, -1448, 1448},
    {1138, -2009, 400, 1703, -1703, -400, 2009, -1138},
    {784, -1892, 1892, -784, -784, 1892, -1892, 784},
    {400, -1138, 1703, -2009, 2009, -1703, 1138, -400}
};
constexpr int scan[64] = {
    0, 1, 8, 16, 9, 2, 3, 10, 17, 24, 32, 25, 18, 11, 4, 5, 12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6, 7, 14, 21, 28, 35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63
};

using Coeff = array<int, 64>;
template<bool inverse, int shift> inline void pass(const int* src, int* dst) {
    for (int y = 0; y < 8; ++y) {
        for (int x = 0; x < 8; ++x) {
            int sum = 1 << (shift-1);
            for (int k = 0; k < 8; ++k) sum += src[y*8+k] *
                (inverse ? basis[k][x] : basis[x][k]);
            dst[8*x+y] = sum >> shift;
        }
    }
}
void forward(const Plane& src, int x, int y, const Byte* pred, Coeff& c) {
    Coeff residual, tmp;
    for (int j = 0; j < 8; ++j)
        for (int i = 0; i < 8; ++i)
            residual[8*j+i] = src.row(y+j)[x+i] - pred[16*j+i];
    pass<false,8>(residual.data(),tmp.data());
    pass<false,12>(tmp.data(),c.data());
}
void reconstruct(Plane& dst, int x, int y, const Byte* pred, const Coeff& c, bool ac) {
    Coeff residual, tmp;
    if (ac) {
        pass<true,12>(c.data(),tmp.data());
        pass<true,16>(tmp.data(),residual.data());
    } else residual.fill((c[0]+64)>>7);
    for (int j = 0; j < 8; ++j)
        for (int i = 0; i < 8; ++i)
            dst.row(y+j)[x+i] = Byte(clamp(pred[16*j+i]+residual[8*j+i],0,255));
}

// Estimate each syntax bit with the entropy model on entering this block.
// Emission below updates the actual model only after selecting a path.
struct Rate {
    const Models& model;
    double bits = 0;
    double value(int ctx, bool v) const {
        static const auto lut = [] {
            array<double,4097> a{};
            for (int i=1; i<=4096; ++i) a[i] = 12.0 - std::log2(double(i));
            return a;
        }();
        int p = model.zero[ctx];
        return lut[v ? 4096-p : p];
    }
    bool bit(int ctx, bool v) { bits += value(ctx,v); return v; }
};

// GAL13/14: a reversible entropy-layer transcode of GAL11/12.
// Only symbols decoded so far may affect this model. Its 8 MiB table
// starts at zero for every stream; the decoder needs no side weights.
struct BoundaryModel {
    std::vector<int> w;
    Models initial;
    U32 bits=0,prev=0;
    int activity=0,modes=0,spread=0,axis=0,texture=0,kind=0,shape=0,loc=0;
    void start(const array<Motion,3>& around,int near,int count,bool large) {
        activity=near;shape=large?5:0;kind=0;axis=0;texture=0;
        auto mode=[](int m){return m<5?0:m-4;};
        modes=mode(around[0].mode)+4*mode(around[1].mode)+16*mode(around[2].mode);
        auto gap=[](Vec a,Vec b){return std::abs(a.x-b.x)+std::abs(a.y-b.y);};
        int d=0;
        for(int i=0;i<2;i++) d+=gap(around[i].a,around[i+1].a)+gap(around[i].b,around[i+1].b);
        spread=min(7,int(std::bit_width(unsigned(d))));loc=count;
    }
    void projection(const Byte* b,int n,int stride,int mode,int partition) {
        int h=0,v=0;
        for(int j=0;j<n-1;++j) for(int i=0;i<n-1;++i) {
            auto p=b+j*stride+i;
            h+=std::abs(p[0]-p[1]);
            v+=std::abs(p[0]-p[stride]);
        }
        texture=min(7,int(std::bit_width(unsigned((h+v)/(n*n)))));
        axis=int(2*h>v)+int(h>v)+int(h>2*v);
        kind=mode+8;shape=partition;
    }
    int near=0,band=0,age=0,parents=0,mass=0,dc=0,density=0,polarity=0,direction=0,fn=0;
    std::int64_t above[32],left[32];
    int border[32],tilex=0,tiley=0,tile_n=0,origin=0,mask=0,sx=0,sy=0,coherence=0,category=0;
    // An already reconstructed top/left edge is a proxy for the
    // adjacent unknown samples. Transform its difference from the
    // predictor along each axis. Subtract each decoded coefficient's
    // contribution immediately, leaving the remaining edge constraints.
    // The signs and strengths predict both occupancy and coefficient
    // polarity without transmitting regression parameters.
    template<class T> void prepare(const Plane& dst,int x,int y,const Byte* pred,int n,int stride,const T& matrix) {
        tilex=tiley=0;
        tile_n=n;
        mask=(x>0)+2*int(y>0);
        for(int u=0;u<n;++u) {
            std::int64_t a=0,b=0;
            border[u]=matrix[u][0];
            for(int i=0;i<n;++i) {
                if(y) a+=matrix[u][i]*16*(int(dst.row(y-1)[x+i])-pred[i]);
                if(x) b+=matrix[u][i]*16*(int(dst.row(y+i)[x-1])-pred[stride*i]);
            }
            above[u]=a;left[u]=b;
        }
    }
    void prefix(int index,int scale) {
        int x=tilex+index%8,y=tiley+index/8;
        origin=x+32*y;
        auto strength=[&](std::int64_t d) {
            int level=int(std::bit_width(U64(std::abs(d)*4/(scale*border[0]+1))));
            return !level?0:2*min(6,level)-int(d<0);
        };
        auto a=(mask&2)?above[x]:0,b=(mask&1)?left[y]:0;
        sx=strength(a);sy=strength(b);coherence=strength(a+b);
        category=min(5,int(std::bit_width(unsigned(x+y))));
    }
    void absorb(int v) {
        int x=origin%32,y=origin/32;
        above[x]-=std::int64_t(v)*border[y];
        left[y]-=std::int64_t(v)*border[x];
    }
    // Causal coefficient neighborhood of this zigzag position.
    void grid(const array<int,64>& c,int pos,int q,int previous,int last,int context) {
        int k=scan[pos],x=k&7,y=k>>3;
        int a=x?c[k-1]:0,b=y?c[k-8]:0,d=x&&y?c[k-9]:0;
        int ax=std::abs(a),ay=std::abs(b),ad=std::abs(d);
        mass=min(7,(ax+ay+ad+q/2)/q);
        parents=(a!=0)+2*(b!=0)+4*(d!=0);
        dc=min(5,(std::abs(c[0])+q/2)/q);
        polarity=(a<0)+2*(b<0)+4*(d<0);
        near=context;
        band=int(std::bit_width(unsigned(pos)));
        age=min(7,pos-last);
        direction=(x>y)+2*(!x||!y);
        density=min(7,8*previous/(pos+1));
        fn=min(15,x+y);
    }

    int layer=0;
    static constexpr int gain=10;
    static constexpr int prior=512;
    BoundaryModel():w(1<<21) {}
    // Integer inverse of the same monotone sigmoid at both endpoints.
    static int invert(int p) {
        static const auto table=[] {
            array<int,4097> a{};
            for(int q=0;q<=4096;++q) {
                int lo=-8192,hi=8192;
                while(lo<hi) {
                    int m=(lo+hi)>>1;
                    if(Blend::probability(m)>q) lo=m+1;
                    else hi=m;
                }
                a[q]=lo;
            }
            return a;
        }();
        return table[p];
    }
    static U32 hash(U32 a) {
        a=(a^(a>>16))*0x7feb352dU;
        a=(a^(a>>15))*0x846ca68bU;
        return a^(a>>16);
    }
    bool process(Reader& input,Writer* output,Writer* check,int c,bool packed) {
        // Share equivalent subband syntax across transform sizes.
        // Context slots 1..29 are disjoint 64 Ki-entry hash tables;
        // their collisions are part of the stream definition.
        int tag=c;
        int freq=-1;
        if(c>=200&&c<3400) freq=(c-200)%800;
        if(c>=6200&&c<12600) freq=(c-6200)%800;
        if(c>=15000&&c<21400) freq=(c-15000)%800;
        if(freq>=0) tag=22000+freq;
        auto slot=[&](int k,U32 v){return k*65536+int(hash(v)&65535);};
        int logit=invert(initial.zero[c]);
        array<int,10> ids{
            c,32768+tag,slot(1,4*c+layer),slot(2,4*tag+layer),
            slot(3,8*c+(bits&7)),slot(4,64*tag+(bits&63)),
            slot(5,512*tag+(bits&511)),slot(6,32768*U32(tag)+prev),
            slot(7,65536*U32(c)+(bits&65535)),slot(8,32*c+((logit+8192)>>10))
        };
        array<int,7> extra{};
        bool spectral=freq>=40 && freq<=700;
        if(spectral) {
            int kind=(freq<100)?freq%2:(freq<400?2:3+min(6,(freq-400)%12));
            if(freq==700) kind=10;
            int local=kind*8+band;
            extra={
                slot(9,((local*4+direction)*8+parents)*4+min(age,3)),
                slot(10,((local*6+dc)*8+mass)*4+min(density,3)),
                slot(11,((kind*16+fn)*8+mass)*4+direction),
                slot(12,((kind*8+parents)*8+polarity)*4+direction),
                slot(13,((tag*8+mass)*4+direction)),
                slot(14,((kind*8+density)*16+fn)*8+near),
                slot(15,((local*4+direction)*8+age)*8+density)};
        }
        array<int,7> geom;
        if(freq<0) {
            geom={slot(16,64*c+modes),slot(17,8*c+spread),
                  slot(18,8*c+activity),slot(19,16*c+loc),
                  slot(20,((c*4+layer)*8+spread)*4+min(activity,3)),
                  slot(21,((c*4+layer)*16+(modes&15))*8+min(spread,3)),
                  slot(22,((c*4+layer)*8+activity)*8+(bits&7))};
        } else {
            int channel=freq<40?freq:freq<100?42:freq<400?43:44+min(6,(freq-400)%12);
            geom={slot(16,tag*16+kind),slot(17,tag*8+texture),
                  slot(18,(tag*4+axis)*4+layer),slot(19,tag*8+shape),
                  slot(20,((channel*8+texture)*8+band)*16+kind),
                  slot(21,((channel*8+texture)*8+spread)*8+activity),
                  slot(22,((channel*4+axis)*4+direction)*8+band)};
        }
        int z=0;for(auto k:ids)z+=w[k];
        for(auto k:geom)z+=w[k];
        if(spectral) for(auto k:extra)z+=w[k];
        bool signed_symbol=freq==35 || freq==700;
        array<int,7> boundary{};
        if(signed_symbol) {
            int family=(kind>=13)+2*int(tile_n==8)+4*int(freq==35);
            boundary={slot(23,coherence*8+family),
                      slot(24,(sx*16+sy)*8+category),
                      slot(25,(sx*16+sy)*8+family),
                      slot(26,((coherence*8+category)*16+kind)*4+shape),
                      slot(27,((sx*16+sy)*8+category)*8+texture),
                      slot(28,((coherence*4+layer)*8+activity)*8+texture),
                      slot(29,((coherence*8+category)*8+layer)*16+kind)};
            for(auto k:boundary) z+=w[k];
        }
        array<int,7> bias{};
        if(freq>=0 && !signed_symbol) {
            int family=freq<40?min(freq/12,2):freq<100?3:freq<400?4:5+min(4,(freq-400)%12);
            int amp=(coherence+1)/2;
            int a=(sx+1)/2,b=(sy+1)/2;
            int norm=min(7,(a+b+1)/2);
            int u=family*8+category;
            bias={slot(23,2048+((u*8+amp)*8+texture)),
                  slot(24,65536+((u*8+a)*8+b)*2+int(kind>=13)),
                  slot(25,65536+((tag*8+amp)*8+norm)),
                  slot(26,65536+((u*8+amp)*8+activity)*8+shape),
                  slot(27,65536+((u*8+amp)*16+kind)*4+axis),
                  slot(28,65536+((u*8+norm)*8+mass)*8+parents),
                  slot(29,65536+((tag*8+amp)*8+category)*8+norm)};
            for(auto k:bias) z+=w[k];
        }
        // A half-weight ordinary arithmetic prior plus online log odds.
        // At most 31 terms of absolute value <= 2^22 fit in int32.
        U32 prob=Blend::probability((logit*prior>>10)+(z>>gain));
        bool b=packed?input.fixed(prob,false):input.bit(c,false);
        if(output) {
            if(packed) {output->bit(c,b);check->fixed(prob,b);}
            else {output->fixed(prob,b);check->bit(c,b);}
        }
        int err=int(prob)-(b?0:4096);
        for(auto k:ids) w[k]=clamp(w[k]+err,-4194304,4194304);
        if(spectral) for(auto k:extra) w[k]=clamp(w[k]+err,-4194304,4194304);
        for(auto k:geom) w[k]=clamp(w[k]+err,-4194304,4194304);
        if(signed_symbol) for(auto k:boundary) w[k]=clamp(w[k]+err,-4194304,4194304);
        if(freq>=0 && !signed_symbol) for(auto k:bias) w[k]=clamp(w[k]+err,-4194304,4194304);
        initial.update(c,b);
        bits=(bits<<1)|b;prev=tag;
        return b;
    }
};
struct Replay {
    static constexpr bool encoding=false;
    Reader& input;
    BoundaryModel& model;
    bool packed;
    Writer* output;
    Writer* check;
    bool bit(int ctx,bool) {return model.process(input,output,check,ctx,packed);}
};

double rd_lambda(int q16) { return 0.105 * double(q16) * q16; }

// Shortest path through the zigzag nonzeros, including the whole-block
// skip and the exact terminating context at every possible last position.
// Distortion is computed in scaled orthonormal transform units; the encoder
// keeps one survivor per position, an approximation for adaptive contexts.
int quantize_rd(const Models& model, Coeff& c, int base, int near, int q16, int dcstep,
                double* cost=nullptr) {
    const double lambda = rd_lambda(q16);
    const Rate r{model};
    const double coded = r.value(base+near,true);
    double best = lambda*r.value(base+near,false);
    struct State {
        int pos, level, prev, activity, count;
        double cost;
    };
    array<State,65> path;
    int used=1, final=-1;
    path[0] = {0,0,-1,0,0,lambda*(coded + r.value(base+12+near,false))};
    auto try_level = [&](int v, int step, int magctx, int signctx, int& level) {
        int n=(std::abs(v)+step/2)/step;
        double score=std::numeric_limits<double>::infinity();
        for (int m=n; m>=max(1,n-1); --m) {
            Rate price{model};
            magnitude(price,magctx,m);
            const double rec=m*step;
            const double candidate = rec*(rec-2*std::abs(v)) +
                                     lambda*(price.bits + r.value(signctx,v<0));
            if (candidate<score) { score=candidate; level=v<0?-m:m; }
        }
        return score;
    };
    if (std::abs(c[0])*2 >= dcstep) {
        int level=0;
        double v=try_level(c[0],dcstep,base+24,base+35,level);
        double val=lambda*(coded+r.value(base+12+near,true))+v;
        path[used++]={0,level,-1,0,0,val};
        val+=lambda*r.value(base+40+(near>2),false);
        if (val<best) { best=val; final=1; }
    }
    array<int,64> nz;
    int n=0;
    for (int t=1; t<64; ++t)
        if (2*std::abs(c[scan[t]])>=q16) nz[n++]=t;
    const int first=used;
    for (int j=0;j<n;++j)
        path[used++]={nz[j],0,-1,0,0,std::numeric_limits<double>::infinity()};
    auto stop_ctx=[&](int group,int count) {
        return base+40+group*6+min(count,2)*2+(near>2);
    };
    // A candidate's magnitude cost only depends on its position and on
    // the previous band/activity class, not the whole preceding path.
    // Bands advance monotonically, so four activity slots per position
    // suffice; the mask distinguishes which band last populated them.
    struct Cached { double cost; int level; };
    array<array<Cached,4>,64> prices;
    array<unsigned,64> valid{};
    for(int i=0;i<used;++i) {
        const State s=path[i];
        const int start=s.pos+1;
        const int group=min(5,int(std::bit_width(unsigned(start)))-1);
        const int stop=stop_ctx(group,s.count);
        if (i>=first) {
            double val=s.cost+(start>63?0:lambda*r.value(stop,false));
            if (val<best) { best=val; final=i; }
        }
        const int slot=min(s.activity,3), key=group*4+slot;
        const int mctx=base+400+key*12;
        int pos=start;
        double prefix=s.cost+(i?lambda*r.value(stop,true):0);
        auto sig_ctx=[&](int k) {
            const int band=int(std::bit_width(unsigned(k)))-1;
            return base+100+48*band+12*min(3,k-start)+min(s.count,2)*4+min(near/2,3);
        };
        for(int j=max(first,i+1);j<used;++j) {
            State& z=path[j];
            while(pos<z.pos) prefix+=lambda*r.value(sig_ctx(pos++),false);
            auto& price=prices[pos][slot];
            if (!(valid[pos] & (1u<<key))) {
                int level=0;
                price.cost=try_level(c[scan[pos]],q16,mctx,base+700,level);
                price.level=level;
                valid[pos]|=(1u<<key);
            }
            const int level=price.level;
            const double val=prefix+price.cost+(pos<63?lambda*r.value(sig_ctx(pos),true):0);
            if (val<z.cost)
                z={pos,level,i,(s.activity+min(std::abs(level),8))>>1,s.count+1,val};
        }
    }
    if (cost) {
        *cost=best;
        for (int v:c) *cost+=double(v)*v;
    }
    c.fill(0);
    if (final<0) return -1;
    for (int i=final; i>=0; i=path[i].prev) c[scan[path[i].pos]]=path[i].level;
    return path[final].pos;
}

// Test motion and prediction jointly with coefficient coding. Compute the
// rate estimate from a frozen model, discard proposals when the cost of
// their already-coded subblocks alone would lose, then re-encode the winner
// with the real evolving contexts. No decisions need decoder side data.
Motion select_motion_rd(const Models& model, const Picture& src, const Picture& cur,
                     const Picture* a, const Picture* b, int x, int y, Motion pred,
                     Motion global, Motion seeds, int q16, int da, int db, int type, int initial, MotionPrior prior,
                     const array<Motion,3>* neighbors=nullptr) {
    const int q = (q16 + 8) / 16;
    Motion choice;
    double best = std::numeric_limits<double>::infinity();
    array<Motion,64> tried;
    int ntried=0;
    auto score = [&](Motion m) {
        const auto allowed=[](Vec v) {
            return std::abs(v.x)<=4096 && std::abs(v.y)<=4096;
        };
        if (!allowed(m.a) || !allowed(m.b)) return;
        for (int k=0; k<ntried; ++k) {
            const auto& v=tried[k];
            if (m.mode==v.mode && m.a==v.a && m.b==v.b) return;
        }
        require(ntried<int(tried.size()),"candidate overflow");
        tried[ntried++]=m;
        Rate rate{model};
        m=motion_code(rate,pred,m,a!=nullptr,b!=nullptr,da,db,type,prior);
        double cost=rd_lambda(q16)*rate.bits;
        int near=initial;
        for (int p=0; p<3; ++p) {
            Block buf;
            const int n=p?8:16, xx=x/(p?2:1), yy=y/(p?2:1);
            if (p) projection<8>(buf,cur.p[p],xx,yy,a,b,p,m);
            else projection<16>(buf,cur.p[p],xx,yy,a,b,p,m);
            const int step=p?max(12,(q16*7+4)/8):q16, dc=max(12,(step*7+4)/8);
            const int base=200+800*((p!=0)*2+(m.mode<5));
            for (int h=0; h<n; h+=8) for (int w=0; w<n; w+=8) {
                if (cost>=best) return;
                Coeff c;
                forward(src.p[p],xx+w,yy+h,buf.data()+h*16+w,c);
                double sub=0;
                int last=quantize_rd(model,c,base,near,step,dc,&sub);
                cost+=sub;
                int count=0;
                for(int i=0; i<=last; ++i) count+=(c[scan[i]]!=0);
                near=(near+min(7,int(std::bit_width(unsigned(count))))+1)/2;
            }
        }
        if (cost<best) { choice=m; best=cost; }
    };
    if (a) {
        auto f=search(src.p[0],a->p[0],x,y,pred.a,global.a,q,&seeds.a);
        int value=f.score;
        if (b) {
            auto g=search(src.p[0],b->p[0],x,y,pred.b,global.b,q,&seeds.b);
            value=min(value,g.score);
            score({7,pred.a,pred.b});
            score({7,f.mv,temporal(f.mv,-db,da)});
            score({7,temporal(g.mv,-da,db),g.mv});
            score({7,f.mv,g.mv});
            score({6,{},pred.b});
            score({6,{},g.mv});
            score({7,global.a,global.b});
        }
        score({5,pred.a,{}});
        score({5,f.mv,{}});
        score({5,global.a,{}});
        if(neighbors) for(auto m:*neighbors) if(m.mode>=5) score(m);
        if(neighbors && q>=5 && value>q*12) {
            // Refine the winning rate-distortion hypothesis, not just the
            // translation minimizing SAD, in its local half-sample region.
            const auto center=choice;
            if(center.mode==7) {
                for(int dy=-1;dy<=1;++dy) for(int dx=-1;dx<=1;++dx) {
                    if(!dx && !dy) continue;
                    score({7,center.a+Vec{dx,dy},center.b-Vec{dx,dy}});
                }
            }
            if(center.mode!=6) {
                const auto m=choice;
                for(int dy=-1;dy<=1;++dy) for(int dx=-1;dx<=1;++dx)
                    if(dx || dy) score({m.mode,m.a+Vec{dx,dy},m.b});
            }
            if(center.mode!=5) {
                const auto m=choice;
                for(int dy=-1;dy<=1;++dy) for(int dx=-1;dx<=1;++dx)
                    if(dx || dy) score({m.mode,m.a,m.b+Vec{dx,dy}});
            }
        }
        if (value<=q*40) return choice;
    }
    for (int mode=0; mode<5; ++mode) score({mode,{},{}});
    array<std::pair<int,int>,8> costs;
    for (int k=1;k<=8;++k) {
        Block buf;
        intra<16>(buf,cur.p[0],x,y,-k);
        costs[k-1]={sad16(src.p[0].row(y)+x,src.p[0].stride,buf.data(),16),-k};
    }
    std::partial_sort(costs.begin(),costs.begin()+3,costs.end());
    for (int i=0;i<3;++i) score({costs[i].second,{},{}});
    return choice;
}

template<class IO>
int frequency(IO& io,Coeff& c,int base,int q16,int near,int limit) {
    const int dcstep=max(12,(q16*7+4)/8);
    int last=-1;
    if constexpr(IO::encoding) last=quantize_rd(io.model,c,base,near,q16,dcstep);
    int count = 0;
    if constexpr(std::is_same_v<IO,Replay>) io.model.prefix(0,dcstep);
    if (io.bit(base + near, last >= 0)) {
        int dc = c[0];
        if (io.bit(base + 12 + near, dc != 0)) {
            int mag = magnitude(io,base+24,std::abs(dc));
            require(mag*dcstep <= limit, "DC coefficient out of range");
            if constexpr(std::is_same_v<IO,Replay>) io.model.prefix(0,dcstep*mag);
            c[0] = sign(io,base+35,mag,dc)*dcstep;
            if constexpr(std::is_same_v<IO,Replay>) io.model.absorb(c[0]);
            count = 1;
        }
        int start = 1, activity = 0, ac_count = 0;
        while (start <= 63) {
            int group = min(5, int(std::bit_width(unsigned(start)))-1);
            const int stop_ctx = base + 40 + group * 6 + min(ac_count,2)*2 + (near>2);
            if constexpr(std::is_same_v<IO,Replay>) {io.model.grid(c,start,q16,ac_count,start,near);io.model.prefix(scan[start],q16);}
            if ((count != 0) && !io.bit(stop_ctx,last >= start)) break;
            int pos = start;
            while (pos < 63) {
                int band = int(std::bit_width(unsigned(pos)))-1;
                int gap = min(3, pos - start);
                int sig_ctx = base + 100 + 48*band + 12*gap + min(ac_count,2)*4 + min(near/2,3);
                if constexpr(std::is_same_v<IO,Replay>) {io.model.grid(c,pos,q16,ac_count,start,near);io.model.prefix(scan[pos],q16);}
                if (io.bit(sig_ctx,c[scan[pos]] != 0)) break;
                ++pos;
            }
            if constexpr(std::is_same_v<IO,Replay>) {io.model.grid(c,pos,q16,ac_count,start,near);io.model.prefix(scan[pos],q16);}
            int& v = c[scan[pos]];
            int mag_ctx = base + 400 + (group*4 + min(activity,3))*12;
            int mag = magnitude(io,mag_ctx,std::abs(v));
            require(mag*q16 <= limit, "AC coefficient out of range");
            if constexpr(std::is_same_v<IO,Replay>) io.model.prefix(scan[pos],q16*mag);
            v = sign(io,base+700,mag,v)*q16;
            if constexpr(std::is_same_v<IO,Replay>) io.model.absorb(v);
            activity = (activity + min(mag,8)) >> 1;
            start = pos + 1;
            ++count;
            ++ac_count;
        }
    }
    return count;
}

template<class IO>
int residual_code(IO& io, Plane& dst, const Plane* src, int x, int y, const Byte* pred,
                  bool spatial, int p, int q16, int near) {
    Coeff c{};
    const int base = 200 + 800 * ((p != 0)*2 + int(spatial));
    if constexpr (IO::encoding) forward(*src,x,y,pred,c);
    if constexpr(std::is_same_v<IO,Replay>) io.model.prepare(dst,x,y,pred,8,16,basis);
    int count=frequency(io,c,base,q16,near,40000);
    if(count) reconstruct(dst,x,y,pred,c,count>int(c[0]!=0));
    else for(int r=0;r<8;++r) std::memcpy(dst.row(y+r)+x,pred+r*16,8);
    return count;
}

// A second transform scale. Orthogonal DCT-II, basis rounded to 12
// fractional bits, coefficients retained in the same units as the 8x8.
namespace exact {
template<int N> void fine_sample(Block&,const Plane&,int,int,Vec);
}
namespace multiscale {
constexpr int cosine[16][16] = {
    {1024,1024,1024,1024,1024,1024,1024,1024,1024,1024,1024,1024,1024,1024,1024,1024},
    {1441,1386,1277,1119,919,683,420,142,-142,-420,-683,-919,-1119,-1277,-1386,-1441},
    {1420,1204,805,283,-283,-805,-1204,-1420,-1420,-1204,-805,-283,283,805,1204,1420},
    {1386,919,142,-683,-1277,-1441,-1119,-420,420,1119,1441,1277,683,-142,-919,-1386},
    {1338,554,-554,-1338,-1338,-554,554,1338,1338,554,-554,-1338,-1338,-554,554,1338},
    {1277,142,-1119,-1386,-420,919,1441,683,-683,-1441,-919,420,1386,1119,-142,-1277},
    {1204,-283,-1420,-805,805,1420,283,-1204,-1204,283,1420,805,-805,-1420,-283,1204},
    {1119,-683,-1386,142,1441,420,-1277,-919,919,1277,-420,-1441,-142,1386,683,-1119},
    {1024,-1024,-1024,1024,1024,-1024,-1024,1024,1024,-1024,-1024,1024,1024,-1024,-1024,1024},
    {919,-1277,-420,1441,-142,-1386,683,1119,-1119,-683,1386,142,-1441,420,1277,-919},
    {805,-1420,283,1204,-1204,-283,1420,-805,-805,1420,-283,-1204,1204,283,-1420,805},
    {683,-1441,919,420,-1386,1119,142,-1277,1277,-142,-1119,1386,-420,-919,1441,-683},
    {554,-1338,1338,-554,-554,1338,-1338,554,554,-1338,1338,-554,-554,1338,-1338,554},
    {420,-1119,1441,-1277,683,142,-919,1386,-1386,919,-142,-683,1277,-1441,1119,-420},
    {283,-805,1204,-1420,1420,-1204,805,-283,-283,805,-1204,1420,-1420,1204,-805,283},
    {142,-420,683,-919,1119,-1277,1386,-1441,1441,-1386,1277,-1119,919,-683,420,-142}
};
using Tile=array<int,256>;
template<bool inverse,int shift> void transform(const Tile& in,Tile& out) {
    for(int y=0;y<16;++y) for(int x=0;x<16;++x) {
        std::int64_t v=1<<(shift-1);
        for(int i=0;i<16;++i) v+=std::int64_t(in[y*16+i])*(inverse?cosine[i][x]:cosine[x][i]);
        out[x*16+y]=int(v>>shift);
    }
}

template<class IO>
int large(IO& io,Plane& dst,const Plane* src,int x,int y,const Block& pred,
          bool spatial,int q16,int& near) {
    if constexpr(std::is_same_v<IO,Replay>) io.model.prepare(dst,x,y,pred.data(),16,16,cosine);
    Tile tile{},tmp;
    if constexpr(IO::encoding) {
        for(int j=0;j<16;++j) for(int i=0;i<16;++i)
            tile[16*j+i]=int(src->row(y+j)[x+i])-pred[16*j+i];
        transform<false,8>(tile,tmp);
        transform<false,12>(tmp,tile);
    }
    int total=0;
    for(int k=0;k<4;++k) {
        const int offset=8*(k&1)+128*(k>>1);
        Coeff part{};
        for(int j=0;j<8;++j) for(int i=0;i<8;++i)
            part[j*8+i]=tile[offset+j*16+i];
        const int base=6200+800*(k+4*int(spatial));
        if constexpr(std::is_same_v<IO,Replay>) {io.model.tilex=(k&1)*8;io.model.tiley=(k>>1)*8;}
        int count=frequency(io,part,base,q16,near,71000);
        near=(near+min(7,int(std::bit_width(unsigned(count))))+1)/2;
        total+=count;
        for(int j=0;j<8;++j) for(int i=0;i<8;++i)
            tile[offset+j*16+i]=part[j*8+i];
    }
    transform<true,12>(tile,tmp);
    transform<true,16>(tmp,tile);
    for(int j=0;j<16;++j) for(int i=0;i<16;++i)
        dst.row(y+j)[x+i]=Byte(clamp(pred[16*j+i]+tile[16*j+i],0,255));
    return total;
}


// Optional luma subdivision. Each 8x8 may refer to the reconstructed
// top/left subblock within its own 16x16 tile.
template<class IO> int direction(IO& io,int parent,int actual) {
    if(!io.bit(5790+(parent<0),parent!=actual)) return parent;
    constexpr array<int,13> order{0,1,2,-8,3,4,-1,-2,-3,-4,-5,-6,-7};
    int rank=int(std::find(order.begin(),order.end(),actual)-order.begin());
    int n=1;
    for(int i=3;i>=0;--i) n=2*n+io.bit(5800+n,(rank>>i)&1);
    require(n-16<13,"bad subblock predictor");
    return order[n-16];
}
template<class IO> int angular(IO& io, Plane& dst,const Plane* src,int x,int y,int parent,
                              int q16,int& near) {
    int count=0;
    for(int j=0;j<16;j+=8) for(int i=0;i<16;i+=8) {
        int selected=parent;
        Block p;
        if constexpr(IO::encoding) {
            double best=std::numeric_limits<double>::infinity();
            for(int k=-8;k<=4;++k) {
                intra<8>(p,dst,x+i,y+j,k);
                Coeff c;
                forward(*src,x+i,y+j,p.data(),c);
                Rate r{io.model};
                direction(r,parent,k);
                double cost=0;
                quantize_rd(io.model,c,1000,near,q16,max(12,(q16*7+4)/8),&cost);
                cost+=rd_lambda(q16)*r.bits;
                if(cost<best) { best=cost; selected=k; }
            }
        }
        selected=direction(io,parent,selected);
        intra<8>(p,dst,x+i,y+j,selected);
        if constexpr(std::is_same_v<IO,Replay>) io.model.projection(p.data(),8,16,selected,4);
        int n=residual_code(io,dst,src,x+i,y+j,p.data(),true,0,q16,near);
        near=(near+min(7,int(std::bit_width(unsigned(n))))+1)/2;
        count+=n;
    }
    return count;
}


// Use a separate motion model in 8x8 luma children. Chroma retains the
// parent motion. A dedicated symbol copies the parent at low cost.
template<class IO> Motion child_vector(IO& io,Motion parent,Motion m,int near,
                                       bool next,int da,int db) {
    bool same=m.mode==parent.mode && (m.mode==6 || m.a==parent.a)
                                   && (m.mode==5 || m.b==parent.b);
    if(!io.bit(13000+min(3,near)+4*int(next),!same)) return parent;
    MotionPrior p{13010,13011,13012,13013,13020,13060};
    return motion_code(io,parent,m,true,next,da,db,0,p);
}

template<class IO> int split_motion(IO& io, Plane& dst,const Plane* src,int x,int y,
                                   Motion parent,const Picture* prev,const Picture* next,
                                   int da,int db,int q16,int& near) {
    int total=0;
    for(int j=0;j<16;j+=8) for(int i=0;i<16;i+=8) {
        int bx=x+i,by=y+j;
        auto predict_child=[&](Block& p,Motion m) {
            if(m.mode<5) intra<8>(p,dst,bx,by,m.mode);
            else projection<16>(p,dst,bx,by,prev,next,0,m);
        };
        Motion selected=parent;
        Block p;
        if constexpr(IO::encoding) {
            using Choice=std::pair<double,Motion>;
            array<Choice,4> choices;
            for(auto& e:choices) e.first=std::numeric_limits<double>::infinity();
            auto consider=[&](Motion m) {
                if(std::abs(m.a.x)>8192 || std::abs(m.a.y)>8192 ||
                   std::abs(m.b.x)>8192 || std::abs(m.b.y)>8192) return;
                Rate cost{io.model};
                m=child_vector(cost,parent,m,near,next!=nullptr,da,db);
                predict_child(p,m);
                int sad=0;
                for(int v=0;v<8;++v) for(int u=0;u<8;++u)
                    sad+=std::abs(int(src->row(by+v)[bx+u])-p[16*v+u]);
                double value=sad+cost.bits*q16/16;
                for(auto& e:choices) if(value<e.first) {
                    std::swap(value,e.first);
                    std::swap(m,e.second);
                }
            };
            consider(parent);
            if(choices.front().first>q16*0.5) {
                for(int dy=-1;dy<=1;++dy) for(int dx=-1;dx<=1;++dx) {
                    Vec d{dx,dy};
                    if(dx || dy || parent.mode!=5) consider({5,parent.a+d,{}});
                    if(!next) continue;
                    if(dx || dy || parent.mode!=6) consider({6,{},parent.b-d});
                    if(dx || dy || parent.mode!=7) consider({7,parent.a+d,parent.b-d});
                }
                for(int k=0;k<3;++k) consider({k,{},{}});
            }
            double best=std::numeric_limits<double>::infinity();
            for(auto& e:choices) {
                if(!std::isfinite(e.first)) continue;
                Motion m=e.second;
                Rate r{io.model};
                child_vector(r,parent,m,near,next!=nullptr,da,db);
                predict_child(p,m);
                Coeff c;
                forward(*src,bx,by,p.data(),c);
                double cost=0;
                quantize_rd(io.model,c,m.mode<5?1000:200,near,q16,max(12,(q16*7+4)/8),&cost);
                cost+=rd_lambda(q16)*r.bits;
                if(cost<best) { best=cost; selected=m; }
            }
        }
        selected=child_vector(io,parent,selected,near,next!=nullptr,da,db);
        predict_child(p,selected);
        if constexpr(std::is_same_v<IO,Replay>) io.model.projection(p.data(),8,16,selected.mode,4);
        int n=residual_code(io,dst,src,bx,by,p.data(),selected.mode<5,0,q16,near);
        near=(near+min(7,int(std::bit_width(unsigned(n))))+1)/2;
        total+=n;
    }
    return total;
}

struct TileInfo {
    Motion mv;
    int activity;
};


struct MergeList {
    array<Motion,9> entries{};
    int size=0;
    int find(Motion m) const {
        for(int i=0;i<size;++i) {
            Motion c=entries[i];
            if(c.mode==m.mode && (c.mode==6 || c.a==m.a) && (c.mode==5 || c.b==m.b)) return i;
        }
        return -1;
    }
    void add(Motion m) {
        if(m.mode>=5 && find(m)<0) {
            require(size<int(entries.size()),"merge list overflow");
            entries[size++]=m;
        }
    }
    template<class IO> Motion signal(IO& io,int k,bool next) const {
        int i=0;
        while(i+1<size && io.bit(12600+int(next)*16+i,k>i)) ++i;
        return entries[i];
    }
};

// Preserve GAL9's half-pel vector units, but evaluate the selected
// prediction with GAL10's separable filter (including both chroma planes).
template<int N> void fine_proj(Block& d, const Plane& cur, int x,int y,
                               const Picture* a,const Picture* b,int p,
                               Motion m) {
    if(m.mode<5) return intra<N>(d,cur,x,y,m.mode);
    auto scaled=[](Vec v) { return Vec{4*v.x,4*v.y}; };
    if(m.mode!=6) exact::fine_sample<N>(d,a->p[p],x,y,scaled(m.a));
    if(m.mode==6) exact::fine_sample<N>(d,b->p[p],x,y,scaled(m.b));
    if(m.mode==7) {
        Block e;
        exact::fine_sample<N>(e,b->p[p],x,y,scaled(m.b));
        for(int r=0;r<N;++r) for(int i=0;i<N;++i)
            d[16*r+i]=Byte((d[16*r+i]+e[16*r+i]+1)>>1);
    }
}

struct BlockState {
    Picture& cur;
    const Picture* src;
    const Picture *prev, *next;
    Motion pred;
    MergeList merge;
    MotionPrior prior;
    int x,y,da,db,q16,type,near;
    bool fine=false;

    // Negative or zero modes: merged skip from one of the list entries.
    // 1: explicit skip. 2: four independent 8x8 transforms. 3: unified
    // 16x16 luma transform. 4: 8x8 prediction + transform subdivision.
    template<class IO> TileInfo write(IO& io,Motion m,int mode) const {
        const int ctx=5600+type+3*min(3,near)+12*int(next!=nullptr);
        if(prev && io.bit(ctx,mode<=0)) { m=merge.signal(io,-mode,next!=nullptr); mode=0; }
        else {
            int index=merge.find(m);
            if(prev && io.bit(12700+ctx-5600,index>=0))
                m=merge.signal(io,index,next!=nullptr);
            else m=motion_code(io,pred,m,prev!=nullptr,next!=nullptr,da,db,type,prior);
            if(io.bit(ctx+32+24*int(m.mode<5),mode==1)) mode=1;
            else if(io.bit(ctx+128+24*int(m.mode>=5),mode==4)) mode=4;
            else mode=2+int(io.bit(ctx+80+24*int(m.mode<5),mode==3));
        }
        int total=0, activity=near;
        for(int p=0;p<3;++p) {
            const int n=p?8:16, bx=p?x/2:x, by=p?y/2:y;
            Block b;
            auto& dst=cur.p[p];
            const Plane* original=src?&src->p[p]:nullptr;
            if(fine) {
                if(p) fine_proj<8>(b,dst,bx,by,prev,next,p,m);
                else fine_proj<16>(b,dst,bx,by,prev,next,p,m);
            } else if(p) projection<8>(b,dst,bx,by,prev,next,p,m);
            else projection<16>(b,dst,bx,by,prev,next,p,m);
            if constexpr(std::is_same_v<IO,Replay>) io.model.projection(b.data(),n,16,m.mode,mode);
            if(mode<2) {
                for(int j=0;j<n;++j) std::memcpy(dst.row(by+j)+bx,b.data()+16*j,n);
            } else if(mode==4 && !p) {
                if(m.mode<5) total+=angular(io,dst,original,bx,by,m.mode,q16,activity);
                else total+=split_motion(io,dst,original,bx,by,m,prev,next,da,db,q16,activity);
            } else if(mode==3 && !p) {
                total+=large(io,dst,original,bx,by,b,m.mode<5,q16,activity);
            } else {
                int step=p?max(12,(q16*7+4)/8):q16;
                for(int j=0;j<n;j+=8) for(int i=0;i<n;i+=8) {
                    int count=residual_code(io,dst,original,bx+i,by+j,b.data()+16*j+i,
                                            m.mode<5,p,step,activity);
                    total+=count;
                    activity=(activity+min(7,int(std::bit_width(unsigned(count))))+1)/2;
                }
            }
        }
        return {m,int(std::bit_width(unsigned(total/3)))};
    }

    double squared_error() const {
        double distortion=0;
        for(int p=0;p<3;++p) {
            const auto& dst=cur.p[p];
            const int n=p?8:16, bx=p?x/2:x, by=p?y/2:y;
            int sum=0;
            for(int r=by;r<min(by+n,dst.h);++r) for(int i=bx;i<min(bx+n,dst.w);++i) {
                int e=int(dst.row(r)[i])-src->p[p].row(r)[i];
                sum+=e*e;
            }
            distortion+=sum;
        }
        return distortion;
    }

    // Fork exactly the range state at this coding boundary. Compare actual
    // emitted bytes, pending carries, fractional range and reconstructed
    // sample error. Nothing outside this tile is read back from a trial.
    template<class IO> TileInfo select(IO& io, Motion candidate) const {
        if constexpr(!IO::encoding) return write(io,{},-1);
        else {
            double best=std::numeric_limits<double>::infinity();
            int selected=-1;
            for(int m=prev?1-merge.size:1;m<=4;++m) {
                if(m==4 && candidate.mode>=5 && selected<2 && near==0) continue;
                Models models=io.model;
                Writer trial(models);
                trial.range=io.range;
                trial.low=io.low;
                trial.run=io.run;
                trial.pending=io.pending;
                write(trial,candidate,m);
                auto pending=std::int64_t(trial.data.size()+trial.run)-std::int64_t(io.run);
                double bits=8.0*pending+std::log2(double(io.range)/trial.range);
                double cost=squared_error()+bits*rd_lambda(q16)/256;
                if(cost<best) {best=cost; selected=m;}
            }
            return write(io,candidate,selected);
        }
    }
};
} // namespace multiscale

// GAL3 luma restoration. Each coded picture carries its own small linear
// correction in the payload. Use clipped differences to preserve strong
// edges and separate terms across the 8x8 transform seams. Both sides
// filter the same reconstructed plane before using it as a reference.
namespace restoration {
constexpr int terms=14;
using Weights=array<int,terms>;
inline Weights features(const Plane& r,int x,int y,int t,int u) {
    const auto* p=r.row(y)+x;
    const int s=r.stride, c=*p;
    const int l=p[-1]-c, h=p[1]-c, a=p[-s]-c, b=p[s]-c;
    const int l2=p[-2]-c, h2=p[2]-c, a2=p[-2*s]-c, b2=p[2*s]-c;
    const int d1=p[-s-1]-c, d2=p[-s+1]-c, d3=p[s-1]-c, d4=p[s+1]-c;
    const int edge_x=(x%8==0)?l:(x%8==7?h:0), edge_y=(y%8==0)?a:(y%8==7?b:0);
    Weights f;
    for (int i=0; i<2; ++i) {
        const int limit=i?u:t;
        auto clip=[&](int v){return clamp(v,-limit,limit);};
        f[6*i]=clip(l)+clip(h);
        f[6*i+1]=clip(a)+clip(b);
        f[6*i+2]=clip(edge_x);
        f[6*i+3]=clip(edge_y);
        f[6*i+4]=clip(d1)+clip(d2)+clip(d3)+clip(d4);
        f[6*i+5]=clip(a2)+clip(b2)+clip(l2)+clip(h2);
    }
    f[12]=l+h; f[13]=a+b;
    return f;
}
template<class IO> void signal(IO& io,Weights& w) {
    for(int i=0;i<terms;++i) {
        int& v=w[i];
        if (io.bit(3600+i,v!=0))
            v=sign(io,3620+i,magnitude(io,3650,std::abs(v)),v);
        require(std::abs(v)<=127,"invalid restoration coefficient");
    }
}
Weights fit(const Models& model,const Plane& y,const Plane& r,int t,int u,int q16) {
    double m[terms][terms+1]{};
    const int step=max(1,(r.w*r.h/65536)|1);
    int count=0;
    for(int k=0; k<r.w*r.h; k+=step) {
        const int i=k%r.w,j=k/r.w;
        if (i<2 || j<2 || i+2>=r.w || j+2>=r.h) continue;
        auto f=features(r,i,j,t,u);
        const int d=int(y.row(j)[i])-r.row(j)[i];
        ++count;
        for (int a=0;a<terms;++a) {
            for (int b=0;b<=a;++b) m[a][b]+=f[a]*f[b];
            m[a][terms]+=f[a]*d;
        }
    }
    if (count<128) return {};
    double target[terms];
    for(int a=0;a<terms;++a) {
        m[a][a]+=64.0+count*0.005;
        target[a]=m[a][terms];
        for (int b=0;b<a;++b) m[b][a]=m[a][b];
    }
    for(int a=0;a<terms;++a) {
        double scale=1.0/m[a][a];
        for(int b=a;b<=terms;++b) m[a][b]*=scale;
        for(int j=0;j<terms;++j) if(j!=a) {
            const double v=m[j][a];
            for (int b=a;b<=terms;++b) m[j][b]-=m[a][b]*v;
        }
    }
    Weights w;
    double gain=0;
    for (int i=0;i<terms;++i) {
        w[i]=int(std::round(clamp(128*m[i][terms],-127.,127.)));
        gain+=target[i]*m[i][terms];
    }
    Rate price{model};
    signal(price,w);
    if (gain*step*256<rd_lambda(q16)*price.bits) return {};
    return w;
}
template<class IO> void run(IO& io,Plane& out,const Plane* src,int q16) {
    const int t=max(2,(q16+80)/160), u=max(5,(q16+16)/32);
    Weights w{};
    if constexpr (IO::encoding) w=fit(io.model,*src,out,t,u,q16);
    if (!io.bit(3599,w!=Weights{})) return;
    signal(io,w);
    const Plane r=out;
    for (int y=2;y+2<r.h;++y) for (int x=2;x+2<r.w;++x) {
        const auto f=features(r,x,y,t,u);
        int delta=64;
        for(int i=0;i<terms;++i) delta+=w[i]*f[i];
        out.row(y)[x]=Byte(clamp(r.row(y)[x]+(delta>>7),0,255));
    }
}
} // namespace restoration

// GAL11: code a joint 32x32 region or four ordinary 16x16 tiles.
// A joint partition uses one motion/spatial mode for all three planes.
// Incomplete regions at the right and bottom always use 16x16 tiles.
namespace super {
using Wide=array<int,1024>;
using Pixels=array<Byte,1024>;
// Integer DCT-II. Generate the square basis from a quarter of a
// cosine period at compile time. Each cosine is scaled by 1024,
// except for the DC row which uses 1024/sqrt(2).
constexpr auto matrix=[] {
    constexpr int quarter[33]{
        1024,1023,1019,1013,1004,993,980,964,946,926,903,
        878,851,822,792,759,724,688,650,610,569,526,483,
        438,392,345,297,249,200,150,100,50,0
    };
    array<array<int,32>,32> m{};
    for(int k=0;k<32;++k) for(int i=0;i<32;++i) {
        int phase=(k*(2*i+1))&127;
        if(phase>64) phase=128-phase;
        m[k][i]=!k?724:phase<=32?quarter[phase]:-quarter[64-phase];
    }
    return m;
}();
template<bool inverse,int shift>
void pass(const Wide& input,Wide& output) {
    for(int y=0;y<32;++y) for(int x=0;x<32;++x) {
        std::int64_t v=1<<(shift-1);
        for(int i=0;i<32;++i)
            v+=std::int64_t(input[y*32+i])*(inverse?matrix[i][x]:matrix[x][i]);
        output[32*x+y]=int(v>>shift);
    }
}
template<class IO> int huge(IO& io,Plane& dst,const Plane* src,const Pixels& pred,
                             int x,int y,bool intra,int q,int& a) {
    if constexpr(std::is_same_v<IO,Replay>) io.model.prepare(dst,x,y,pred.data(),32,32,matrix);
    Wide tile{},tmp;
    if constexpr(IO::encoding) {
        for(int j=0;j<32;++j) for(int i=0;i<32;++i)
            tile[32*j+i]=int(src->row(y+j)[x+i])-pred[32*j+i];
        pass<false,8>(tile,tmp);pass<false,12>(tmp,tile);
    }
    int count=0;
    constexpr int order[16]{0,1,4,8,5,2,3,6,9,12,13,10,7,11,14,15};
    for(int k=0;k<16;++k) {
        int h=order[k]/4,v=order[k]%4;
        int base=15000+800*(min(3,h+v)+4*int(intra));
        int offset=256*h+8*v;
        Coeff z;
        for(int j=0;j<8;++j) for(int i=0;i<8;++i)
            z[8*j+i]=tile[offset+32*j+i];
        if constexpr(std::is_same_v<IO,Replay>) {io.model.tilex=v*8;io.model.tiley=h*8;}
        int n=frequency(io,z,base,q,a,135000);
        a=(a+min(7,int(std::bit_width(unsigned(n))))+1)/2;
        count+=n;
        for(int j=0;j<8;++j) for(int i=0;i<8;++i)
            tile[offset+32*j+i]=z[8*j+i];
    }
    pass<true,12>(tile,tmp);pass<true,16>(tmp,tile);
    for(int j=0;j<32;++j) for(int i=0;i<32;++i)
        dst.row(y+j)[x+i]=Byte(clamp(pred[32*j+i]+tile[32*j+i],0,255));
    return count;
}
struct Region {
    Picture& cur;
    const Picture *src,*prev,*next;
    Motion global;
    int da,db,q16,cols,rows;
    const Seeds &forward,&backward;
    std::vector<multiscale::TileInfo> cells;
    multiscale::TileInfo& at(int i,int j) {return cells[j*cols+i];}
    auto local(int i,int j,array<Motion,3>& neighbors) {
        const auto blank=multiscale::TileInfo{Motion{},0};
        auto left=i?at(i-1,j):blank;
        auto up=j?at(i,j-1):blank;
        // Bottom-right children cannot see into the next group.
        auto ur=j && i+1<cols && !((i&1)&&(j&1))?at(i+1,j-1):up;
        neighbors={left.mv,up.mv,ur.mv};
        Motion pred;
        if(!j) pred=left.mv;
        else if(!i) pred=up.mv;
        else {pred.a=med(left.mv.a,up.mv.a,ur.mv.a);
              pred.b=med(left.mv.b,up.mv.b,ur.mv.b);}
        int type=int(left.mv.mode<5)+int(up.mv.mode<5);
        int near=min(7,(left.activity+up.activity)/2);
        auto prior=MotionPrior::derive(left.mv,up.mv,ur.mv,type,near,next!=nullptr);
        Motion merge{next?7:5,pred.a,pred.b};
        if(next && left.mv.mode==up.mv.mode && (left.mv.mode==5 || left.mv.mode==6)) {
            merge.mode=left.mv.mode;
            if(merge.mode==5) merge.b=temporal(merge.a,-db,da);
            else merge.a=temporal(merge.b,-da,db);
        }
        multiscale::MergeList list;
        if(prev) {
            list.add(merge);list.add(left.mv);list.add(up.mv);list.add(ur.mv);
            if(next) {
                list.add({7,pred.a,pred.b});
                list.add({7,pred.a,temporal(pred.a,-db,da)});
                list.add({7,temporal(pred.b,-da,db),pred.b});
                list.add({6,temporal(pred.b,-da,db),pred.b});
            }
            list.add({5,pred.a,next?temporal(pred.a,-db,da):Vec{}});
        }
        return multiscale::BlockState{cur,src,prev,next,pred,list,prior,
                                      16*i,16*j,da,db,q16,type,near,true};
    }

    template<class IO> void separate(IO& io,int i0,int j0) {
        for(int j=j0;j<min(rows,j0+2);++j) for(int i=i0;i<min(cols,i0+2);++i) {
            array<Motion,3> neighbors;
            auto st=local(i,j,neighbors);
            Motion m;
            if constexpr(IO::encoding) m=select_motion_rd(io.model,*src,cur,prev,next,16*i,16*j,
                st.pred,global,{0,forward.get(i*16,j*16),backward.get(i*16,j*16)},
                q16,da,db,st.type,st.near,st.prior,&neighbors);
            if constexpr(std::is_same_v<IO,Replay>) io.model.start(neighbors,st.near,st.merge.size,false);
            at(i,j)=st.select(io,m);
        }
    }

    void predict(Pixels& b,int i,int j,int p,Motion m) const {
        int n=p?16:32,x=i*n/2,y=j*n/2;
        const Plane& plane=cur.p[p];
        if(m.mode>=5) {
            for(int u=0;u<n;u+=n/2) for(int v=0;v<n;v+=n/2) {
                Block a;
                if(p) multiscale::fine_proj<8>(a,plane,x+u,y+v,prev,next,p,m);
                else multiscale::fine_proj<16>(a,plane,x+u,y+v,prev,next,p,m);
                for(int r=0;r<n/2;++r)
                    std::memcpy(b.data()+32*(v+r)+u,a.data()+16*r,n/2);
            }
            return;
        }
        int dc=0;
        array<int,32> top{},left{};
        for(int r=0;r<n;++r) {
            top[r]=y?plane.row(y-1)[x+r]:128;
            left[r]=x?plane.row(y+r)[x-1]:128;
            dc+=top[r]+left[r];
        }
        dc=(dc+n)/(2*n);
        int corner=x&&y?plane.row(y-1)[x-1]:128;
        for(int r=0;r<n;++r) for(int k=0;k<n;++k) {
            int val=dc;
            if(m.mode==1) val=top[k];
            if(m.mode==2) val=left[r];
            if(m.mode==3) val=clamp(top[k]+left[r]-corner,0,255);
            if(m.mode==4) val=(top[k]+left[r]+1)/2;
            b[32*r+k]=Byte(val);
        }
    }

    template<class IO> void write(IO& io,int i,int j,int mode,Motion m) {
        array<Motion,3> neighbors;
        auto st=local(i,j,neighbors);
        if constexpr(std::is_same_v<IO,Replay>) io.model.start(neighbors,st.near,st.merge.size,true);
        int ctx=14000+st.type+3*int(st.near!=0)+6*int(next!=nullptr)+12*int(prev!=nullptr);
        if(!io.bit(ctx,mode>0)) return separate(io,i,j);
        int k=st.merge.find(m);
        if(prev && io.bit(ctx+32,k>=0)) m=st.merge.signal(io,k,next!=nullptr);
        else m=motion_code(io,st.pred,m,prev!=nullptr,next!=nullptr,da,db,st.type,st.prior);
        require(m.mode>=0,"invalid large mode");
        bool skip=m.mode>=5 && io.bit(ctx+64,mode==1);
        int total=0,a=st.near;
        for(int p=0;p<3;++p) {
            int n=p?16:32,x=i*n/2,y=j*n/2;
            auto& dst=cur.p[p];
            Pixels b;
            predict(b,i,j,p,m);
            if constexpr(std::is_same_v<IO,Replay>) io.model.projection(b.data(),n,32,m.mode,5);
            if(skip) {
                for(int r=0;r<n;++r) std::memcpy(dst.row(y+r)+x,b.data()+r*32,n);
            } else if(!p) total+=huge(io,dst,src?&src->p[p]:nullptr,b,x,y,m.mode<5,q16,a);
            else {
                Block c;
                for(int r=0;r<16;++r) std::memcpy(c.data()+r*16,b.data()+r*32,16);
                total+=multiscale::large(io,dst,src?&src->p[p]:nullptr,x,y,c,m.mode<5,
                                         max(12,(q16*7+4)/8),a);
            }
        }
        for(int h=0;h<2;++h) for(int w=0;w<2;++w)
            at(i+w,j+h)={m,int(std::bit_width(unsigned(total/12)))};
    }
    int error(int i,int j) {
        int sum=0;
        for(int p=0;p<3;++p) {
            int n=p?16:32,x=i*n/2,y=j*n/2;
            for(int r=0;r<n;++r) for(int k=0;k<n;++k) {
                int v=int(cur.p[p].row(y+r)[x+k])-src->p[p].row(y+r)[x+k];
                sum+=v*v;
            }
        }
        return sum;
    }
    template<class IO> void code(IO& io,int i,int j) {
        if(i*16+32>cur.p[0].w || j*16+32>cur.p[0].h) return separate(io,i,j);
        if constexpr(!IO::encoding) write(io,i,j,0,{});
        else {
            // Snapshot output bytes, pending arithmetic carries, contexts,
            // reconstructed samples and motion state together. Every new
            // trial overwrites the whole region before it is scored.
            Models winning;
            Writer kept(winning);
            array<Pixels,3> pixels;
            array<multiscale::TileInfo,4> info;
            double best=std::numeric_limits<double>::infinity();
            auto trial=[&](int mode,Motion m) {
                Models copy=io.model;
                Writer w(copy);
                w.range=io.range;w.low=io.low;w.run=io.run;w.pending=io.pending;
                write(w,i,j,mode,m);
                auto n=std::int64_t(w.data.size()+w.run)-std::int64_t(io.run);
                double bits=8.*n+std::log2(double(io.range)/w.range);
                double rd=error(i,j)+rd_lambda(q16)/256*bits;
                if(rd>=best) return;
                best=rd;
                kept.range=w.range;kept.run=w.run;kept.low=w.low;kept.pending=w.pending;
                kept.data=std::move(w.data);winning=std::move(copy);
                for(int y=0;y<2;++y) for(int x=0;x<2;++x)
                    info[y*2+x]=at(i+x,j+y);
                for(int p=0;p<3;++p) {
                    int width=p?16:32,x=i*width/2,y=j*width/2;
                    for(int r=0;r<width;++r) std::memcpy(pixels[p].data()+32*r,cur.p[p].row(y+r)+x,width);
                }
            };
            // Only this split trial reads internal tile neighbours. Run
            // it first, before any joint candidate can write into them.
            trial(0,{});
            array<Motion,3> neighbors;
            auto st=local(i,j,neighbors);
            Motion inter{},intra{};
            int min_inter=1<<30,min_intra=1<<30;
            auto consider=[&](Motion m) {
                if(m.mode<0) return;
                Pixels b;
                predict(b,i,j,0,m);
                int sad=0;
                for(int y=0;y<32;++y) for(int x=0;x<32;++x)
                    sad+=std::abs(int(src->p[0].row(j*16+y)[i*16+x])-b[32*y+x]);
                if(m.mode>=5 && sad<min_inter) {inter=m;min_inter=sad;}
                if(m.mode<5 && sad<min_intra) {intra=m;min_intra=sad;}
            };
            for(int k=0;k<st.merge.size;++k) consider(st.merge.entries[k]);
            for(auto x:info) consider(x.mv);
            if(prev) {trial(1,inter);trial(2,inter);}
            if(!prev || min_inter>q16*7) {
                for(int k=0;k<5;++k) consider({k,{},{}});
                trial(2,intra);
            }
            io.range=kept.range;io.low=kept.low;io.run=kept.run;io.pending=kept.pending;
            io.data.insert(io.data.end(),kept.data.begin(),kept.data.end());
            io.model=std::move(winning);
            for(int y=0;y<2;++y) for(int x=0;x<2;++x)
                at(i+x,j+y)=info[y*2+x];
            for(int p=0;p<3;++p) {
                int width=p?16:32,x=i*width/2,y=j*width/2;
                for(int r=0;r<width;++r) std::memcpy(cur.p[p].row(y+r)+x,pixels[p].data()+32*r,width);
            }
        }
    }
};
} // namespace super

template<class IO>
void picture_code(IO& io, Picture& cur, const Picture* src, const Picture* prev,
                  const Picture* next, int da, int db, int q16, int version) {
    int cols = (cur.p[0].w + 15)/16, rows = (cur.p[0].h + 15)/16;
    Motion global;
    Seeds forward, backward;
    if constexpr (IO::encoding) {
        if (prev) {
            auto mv = global_motion(src->p[0], prev->p[0]);
            global.a = {mv[0],mv[1]};
            forward.fit(src->p[0],prev->p[0],global.a);
        }
        if (next) {
            auto mv = global_motion(src->p[0], next->p[0]);
            global.b = {mv[0],mv[1]};
            backward.fit(src->p[0],next->p[0],global.b);
        }
    }
    if(version==11 || version==12) {
        super::Region groups{cur,src,prev,next,global,da,db,q16,cols,rows,forward,backward,{}};
        groups.cells.resize(size_t(cols)*rows);
        for(int j=0;j<rows;j+=2) for(int i=0;i<cols;i+=2)
            groups.code(io,i,j);
        restoration::run(io,cur.p[0],src?&src->p[0]:nullptr,q16);
        return;
    }
    std::vector<Motion> above(cols);
    std::vector<int> activity(cols);
    for (int j = 0; j < rows; ++j) {
        Motion left;
        int recent = 0;
        for (int i = 0; i < cols; ++i) {
            const Motion up = above[i], ur = above[min(cols-1,i+1)];
            Motion pred;
            if (!j) pred = left;
            else if (!i) pred = up;
            else {
                pred.a = med(left.a,up.a,ur.a);
                pred.b = med(left.b,up.b,ur.b);
            }
            int type = (up.mode < 5) + (left.mode < 5);
            int near = min(7,(recent + activity[i])/2), total = 0;
            MotionPrior prior;
            if (version>=5) prior=MotionPrior::derive(left,up,ur,type,near,next!=nullptr);
            Motion mv;
            array<Motion,3> neighbors{left,up,ur};
            if constexpr (IO::encoding)
                mv = select_motion_rd(io.model,*src,cur,prev,next,16*i,16*j,pred,global,
                                   {0,forward.get(i*16,j*16),backward.get(i*16,j*16)},
                                   q16,da,db,type,near,prior,version==9?&neighbors:nullptr);
            if(version==9) {
                Motion merge{next?7:5,pred.a,pred.b};
                if(next && left.mode==up.mode && (left.mode==5 || left.mode==6)) {
                    merge.mode=left.mode;
                    if(merge.mode==5) merge.b=temporal(merge.a,-db,da);
                    else merge.a=temporal(merge.b,-da,db);
                }
                multiscale::MergeList list;
                if(prev) {
                    list.add(merge); list.add(left); list.add(up); list.add(ur);
                    if(next) {
                        list.add({7,pred.a,pred.b});
                        list.add({7,pred.a,temporal(pred.a,-db,da)});
                        list.add({7,temporal(pred.b,-da,db),pred.b});
                        list.add({6,temporal(pred.b,-da,db),pred.b});
                    }
                    list.add({5,pred.a,next?temporal(pred.a,-db,da):Vec{}});
                }
                multiscale::BlockState state{cur,src,prev,next,pred,list,prior,
                                             16*i,16*j,da,db,q16,type,near};
                auto info=state.select(io,mv);
                left=above[i]=info.mv;
                recent=activity[i]=info.activity;
                continue;
            }
            mv = motion_code(io, pred,mv,prev!=nullptr,next!=nullptr,da,db,type,prior);
            left = above[i] = mv;
            for (int p=0; p<3; ++p) {
                Block b;
                const int n = p ? 8 : 16, x = n*i, y = n*j;
                if (p) projection<8>(b,cur.p[p],x,y,prev,next,p,mv);
                else projection<16>(b,cur.p[p],x,y,prev,next,p,mv);
                int step = p ? max(12, (q16*7+4)/8) : q16;
                for (int h=0; h<n; h+=8) for (int w=0; w<n; w+=8) {
                    int count = residual_code(io,cur.p[p],src ? &src->p[p] : nullptr,x+w,y+h,
                                              b.data()+h*16+w,mv.mode<5,p,step,near);
                    total += count;
                    near = (near + min(7,int(std::bit_width(unsigned(count)))) + 1) / 2;
                }
            }
            recent = activity[i] = int(std::bit_width(unsigned(total / 3)));
        }
    }
    if (version>=3) restoration::run(io,cur.p[0],src?&src->p[0]:nullptr,q16);
}

// Q0: exact sample coding. Motion is a conditioning variable, not a
// replacement for the pixels. Per-frame learned weights are transmitted;
// decoding needs only causal reconstructed pixels and integer operations.
namespace exact {

// Quarter-pixel interpolation: retain the unrounded horizontal intermediate
// until the second six-tap pass, then average appropriate half-pixel pairs.
struct HalfGrid {
    int w=0, h=0;
    array<Bytes,4> grid;
    static int six(int a,int b,int c,int d,int e,int f) {
        return a+f - 5*(b+e) + 20*(c+d);
    }
    void make(const Plane& p) {
        w=p.w; h=p.h;
        for (auto& a:grid) a.resize(size_t(w)*h);
        std::vector<std::int16_t> horizontal(size_t(w)*h);
        for(int r=0; r<h; ++r) for(int x=0; x<w; ++x) {
            int k=r*w+x;
            auto f=[&](int d){ return p.row(r)[clamp(x+d,0,w-1)]; };
            grid[0][k]=p.row(r)[x];
            horizontal[k]=std::int16_t(six(f(-2),f(-1),f(0),f(1),f(2),f(3)));
            grid[1][k]=Byte(clamp((horizontal[k]+16)>>5,0,255));
        }
        for(int r=0; r<h; ++r) {
            int rr[6];
            for(int i=0;i<6;++i) rr[i]=clamp(r+i-2,0,h-1)*w;
            for(int x=0;x<w;++x) {
                auto filter=[&](const auto& v){
                    return six(v[rr[0]+x],v[rr[1]+x],v[rr[2]+x],
                               v[rr[3]+x],v[rr[4]+x],v[rr[5]+x]);
                };
                grid[2][r*w+x]=Byte(clamp((filter(grid[0])+16)>>5,0,255));
                grid[3][r*w+x]=Byte(clamp((filter(horizontal)+512)>>10,0,255));
            }
        }
    }
    void sample(Block& b, int x, int y, Vec v) const {
        int fx=v.x&3, fy=v.y&3;
        int ox=x+(v.x>>2), oy=y+(v.y>>2);
        int a=(fx>>1)+2*(fy>>1), na=0, ma=0;
        int c=a, nc=0, mc=0;
        if ((fx&1) && (fy&1)) {
            a=1; ma=fy>>1; c=2; nc=fx>>1;
        } else if (fx&1) {
            c=(a&2)|((fx==1)?1:0); nc=fx>>1;
        } else if (fy&1) {
            c=(a&1)|((fy==1)?2:0); mc=fy>>1;
        }
        if (ox>=0 && oy>=0 && ox+16<w && oy+16<h) {
            for (int r=0;r<16;++r) {
                const auto* pa=grid[a].data()+w*(oy+r+ma)+ox+na;
                const auto* pc=grid[c].data()+w*(oy+r+mc)+ox+nc;
                if (a==c) std::memcpy(b.data()+r*16,pa,16);
                else for(int k=0;k<16;++k) b[r*16+k]=Byte((pa[k]+pc[k]+1)>>1);
            }
        } else {
            for (int r=0;r<16;++r) for(int k=0;k<16;++k) {
                auto get=[&](int plane,int i,int j){
                    return grid[plane][w*clamp(oy+r+j,0,h-1)+clamp(ox+k+i,0,w-1)];
                };
                b[r*16+k]=Byte((get(a,na,ma)+get(c,nc,mc)+1)>>1);
            }
        }
    }
};

void chroma(Block& b, const Plane& ref, int x, int y, Vec v) {
    const int ox=x+(v.x>>3), oy=y+(v.y>>3);
    const int fx=v.x&7, fy=v.y&7;
    for(int r=0;r<8;++r) for(int k=0;k<8;++k) {
        const int xx=ox+k, yy=oy+r;
        const int t=(8-fx)*ref.sample(xx,yy)+fx*ref.sample(xx+1,yy);
        const int u=(8-fx)*ref.sample(xx,yy+1)+fx*ref.sample(xx+1,yy+1);
        b[r*16+k]=Byte(((8-fy)*t+fy*u+32)>>6);
    }
}
// Six-tap Lanczos-3 phases rounded to signed 1/128 coefficients with
// the DC sum repaired at the central tap. Evaluate only the selected
// block and retain full precision between the passes.
template<int N> void fine_sample(Block& b, const Plane& ref, int x, int y, Vec v) {
    static_assert(N==8 || N==16);
    static constexpr int taps[16][6] = {
        {0, 0, 128, 0, 0, 0},
        {1, -6, 128, 7, -2, 0},
        {3, -11, 125, 15, -4, 0},
        {3, -15, 120, 25, -6, 1},
        {4, -17, 114, 35, -9, 1},
        {4, -18, 107, 45, -11, 1},
        {4, -19, 99, 56, -14, 2},
        {4, -19, 89, 67, -16, 3},
        {3, -17, 78, 78, -17, 3},
        {3, -16, 67, 89, -19, 4},
        {2, -14, 56, 99, -19, 4},
        {1, -11, 45, 107, -18, 4},
        {1, -9, 35, 114, -17, 4},
        {1, -6, 25, 120, -15, 3},
        {0, -4, 15, 125, -11, 3},
        {0, -2, 7, 128, -6, 1},
    };
    constexpr int shift=N==16?3:4;
    auto h=taps[(v.x*(N/8))&15], k=taps[(v.y*(N/8))&15];
    const int ox=x+(v.x>>shift), oy=y+(v.y>>shift);
#if defined(__SSE2__) && !defined(XCODEC_PORTABLE)
    if(ox>=2 && ox+N+3<=ref.w) {
        // Center samples before horizontal filtering. Every row of taps
        // sums to 128 and has L1 norm <= 198, so even a partial sum fits
        // signed 16 bits. The vertical pass keeps full 32-bit precision.
        __m128i sx[6],sy[3],rows[N+5][N/8];
        for(int i=0;i<6;++i) sx[i]=_mm_set1_epi16(short(h[i]));
        for(int i=0;i<3;++i) {
            const short a=short(k[2*i]), c=short(k[2*i+1]);
            sy[i]=_mm_set_epi16(c,a,c,a,c,a,c,a);
        }
        const auto center=_mm_set1_epi16(128);
        for(int r=0;r<N+5;++r) {
            const auto* row=ref.row(clamp(oy+r-2,0,ref.h-1))+ox-2;
            auto lo=_mm_setzero_si128(),hi=_mm_setzero_si128();
            for(int t=0;t<6;++t) {
                auto p=reinterpret_cast<const __m128i*>(row+t);
                __m128i u;
                if constexpr(N==16) u=_mm_loadu_si128(p);
                else u=_mm_loadl_epi64(p);
                auto a=_mm_sub_epi16(_mm_unpacklo_epi8(u,_mm_setzero_si128()),center);
                lo=_mm_add_epi16(lo,_mm_mullo_epi16(a,sx[t]));
                if constexpr(N==16) {
                    auto c=_mm_sub_epi16(_mm_unpackhi_epi8(u,_mm_setzero_si128()),center);
                    hi=_mm_add_epi16(hi,_mm_mullo_epi16(c,sx[t]));
                }
            }
            rows[r][0]=lo;
            if constexpr(N==16) rows[r][1]=hi;
        }
        for(int r=0;r<N;++r) for(int j=0;j<N/8;++j) {
            auto lo=_mm_set1_epi32((128<<14)+8192),hi=lo;
            for(int i=0;i<3;++i) {
                auto a=rows[r+2*i][j],c=rows[r+2*i+1][j];
                lo=_mm_add_epi32(lo,_mm_madd_epi16(_mm_unpacklo_epi16(a,c),sy[i]));
                hi=_mm_add_epi32(hi,_mm_madd_epi16(_mm_unpackhi_epi16(a,c),sy[i]));
            }
            auto v16=_mm_packs_epi32(_mm_srai_epi32(lo,14),_mm_srai_epi32(hi,14));
            _mm_storel_epi64(reinterpret_cast<__m128i*>(b.data()+16*r+8*j),
                             _mm_packus_epi16(v16,v16));
        }
        return;
    }
#endif
    int tmp[N+5][N];
    for(int r=0;r<N+5;++r) {
        const auto* row=ref.row(clamp(oy+r-2,0,ref.h-1));
        if(ox>=2 && ox+N+3<=ref.w) {
            for(int j=0;j<N;++j) {
                int sum=0;
                for(int t=0;t<6;++t) sum+=h[t]*row[ox+j+t-2];
                tmp[r][j]=sum;
            }
        } else for(int j=0;j<N;++j) {
            int sum=0;
            for(int t=0;t<6;++t) sum+=h[t]*row[clamp(ox+j+t-2,0,ref.w-1)];
            tmp[r][j]=sum;
        }
    }
    for(int r=0;r<N;++r) for(int j=0;j<N;++j) {
        int sum=0;
        for(int t=0;t<6;++t) sum+=k[t]*tmp[r+t][j];
        b[r*16+j]=Byte(clamp((sum+8192)>>14,0,255));
    }
}
struct QuarterPair {
    bool fine=false;
    HalfGrid a,b;
    const Picture *left, *right;
    QuarterPair(const Picture *l, const Picture *r, bool active, bool compact=false):
        fine(compact),left(l),right(r) {
        if (!active || fine) return;
        a.make(l->p[0]);
        if(r) b.make(r->p[0]);
    }
    void project(Block& p, int x,int y,int plane, Motion mv) const {
        auto fetch=[&](Block& dst, const Picture& ref, const HalfGrid& grid, Vec v) {
            if(fine) {
                if(!plane) fine_sample<16>(dst,ref.p[0],x,y,v);
                else fine_sample<8>(dst,ref.p[plane],x,y,v);
            } else if(plane) chroma(dst,ref.p[plane],x,y,v);
            else grid.sample(dst,x,y,v);
        };
        if(mv.mode!=6) fetch(p,*left,a,mv.a);
        if(mv.mode!=5) {
            Block other;
            const int n=plane?8:16;
            fetch(other,*right,b,mv.b);
            for(int r=0;r<n;++r) for(int k=0;k<n;++k) {
                int i=r*16+k;
                p[i]=mv.mode==6?other[i]:Byte((other[i]+p[i]+1)>>1);
            }
        }
    }
    Vec half(Vec v) const {
        const int n=fine?4:2;
        return {signed_div(v.x,n),signed_div(v.y,n)};
    }
    // A second encoder-only objective for lossless search. A constant
    // motion-compensation bias can be inexpensive after prediction, unlike
    // a smaller but uncorrelated error. Count approximate residual and
    // horizontal/vertical innovation code lengths rather than raw SAD.
    static int innovation(const Byte* src,int stride,const Block& pred) {
        auto bits=[](int d){ return int(std::bit_width(unsigned(std::abs(d)))); };
        int score=0;
        int above[16]{};
        for(int r=0;r<16;++r) {
            int west=0;
            for(int i=0;i<16;++i) {
                const int d=src[r*stride+i]-pred[16*r+i];
                score+=2*bits(d);
                if(r) score+=bits(d-above[i]);
                if(i) score+=bits(d-west);
                west=above[i]=d;
            }
        }
        return score;
    }
    Motion choose(const Plane& src,int x,int y,Motion pred,Motion global,int da,int db,
                  bool gradients=false) const {
        auto mv1=search(src,left->p[0],x,y,half(pred.a),global.a,2).mv;
        Vec mv2{};
        if(right) mv2=search(src,right->p[0],x,y,half(pred.b),global.b,2).mv;
        Motion best;
        int best_cost=1<<29;
        const auto* ref=src.row(y)+x;
        auto check=[&](Motion m) {
            if(std::abs(m.a.x)>8192 || std::abs(m.a.y)>8192 ||
               std::abs(m.b.x)>8192 || std::abs(m.b.y)>8192) return;
            Block p; project(p,x,y,0,m);
            int cost=gradients?innovation(ref,src.stride,p):sad16(ref,src.stride,p.data(),16);
            const int weight=gradients?4:2;
            if(m.mode!=6) cost+=weight*mv_penalty(m.a-pred.a);
            if(m.mode!=5) cost+=weight*mv_penalty(m.b-pred.b);
            if(cost<best_cost) { best=m; best_cost=cost; }
        };
        auto uni=[&](int mode,Vec u,Vec v) {
            auto try_mv=[&](Vec cand){
                if(mode==5) check({5,cand,{}});
                else check({6,{},cand});
            };
            if(fine) u=u+u;
            try_mv(v);try_mv(u);try_mv({});
            if(fine) {
                for(int j=-2;j<=2;j+=2) for(int i=-2;i<=2;i+=2)
                    if(i||j) try_mv(u+Vec{i,j});
                u=mode==5?best.a:best.b;
            }
            for(int j=-1;j<=1;++j) for(int i=-1;i<=1;++i)
                if(i||j) try_mv(u+Vec{i,j});
            return mode==5?best.a:best.b;
        };
        Vec f=uni(5,mv1+mv1,pred.a);
        if(!right) return best;
        Motion saved=best; int sc=best_cost;
        best_cost=1<<29;
        Vec g=uni(6,mv2+mv2,pred.b);
        if(sc<best_cost) { best=saved; best_cost=sc; }
        check({7,f,g}); check({7,pred.a,pred.b});
        check({7,f,temporal(f,-db,da)});
        check({7,temporal(g,-da,db),g});
        if(best.mode==7) {
            auto center=best;
            for(int j=-1;j<=1;++j) for(int i=-1;i<=1;++i)
                if(i||j) check({7,center.a+Vec{i,j},center.b});
            center=best;
            for(int j=-1;j<=1;++j) for(int i=-1;i<=1;++i)
                if(i||j) check({7,center.a,center.b+Vec{i,j}});
        }
        return best;
    }
};

constexpr int features = 15, classes = 64;
using Feature = array<int,features>;
using Filters = array<Feature,classes>;

struct Row {
    int spatial, temporal, group;
    int base;
    Feature x;
};

inline int log2p(int n) { return int(std::bit_width(unsigned(n))); }

inline Row observe(const Plane& y, const Plane& m, int x, int r, bool inter) {
    auto get=[&](const Plane& p, int i, int j) {
        return i<0 || j<0 || i>=p.w ? 128 : int(p.row(j)[i]);
    };
    int w=get(y,x-1,r), n=get(y,x,r-1), nw=get(y,x-1,r-1), ne=get(y,x+1,r-1);
    int ww=get(y,x-2,r), nn=get(y,x,r-2), nnw=get(y,x-1,r-2), wwn=get(y,x-2,r-1);
    int nne=get(y,x+1,r-2), nee=get(y,x+2,r-1);
    int mc=m.row(r)[x];
    int dw=w-get(m,x-1,r), dn=n-get(m,x,r-1), dnw=nw-get(m,x-1,r-1), dne=ne-get(m,x+1,r-1);
    int spatial=std::abs(w-nw-ww+wwn) + std::abs(n-nw-nn+nnw) + std::abs(ne-n-nne+nn);
    int temporal=std::abs(dw)+std::abs(dn)+std::abs(dnw)+std::abs(dne);
    int scale = spatial < 2 ? 0 : (spatial < 7 ? 1 : (spatial < 20 ? 2 : 3));
    int motion = !inter || temporal > 4*(spatial+2) ? 3 :
                 (temporal==0 ? 0 : (temporal <= spatial+1 ? 1 : 2));
    int edge = int(!(x&3)) + 2*int(!(r&3));
    int base=w+n-nw;
    Feature f={w,n,nw,ne,ww,nn,nnw,wwn,nne,nee,mc,mc+dw,mc+dn,mc+dnw,mc+dne};
    for (int& v:f) v-=base;
    if (!inter) for (int i=10; i<features; ++i) f[i]=0;
    return {spatial,temporal,scale*16+motion*4+edge,base,f};
}

struct Statistics {
    double ata[features][features+1]{};
    int count = 0;
    void add(const Row& row, int sample) {
        const auto& x=row.x;
        const int value=sample-row.base;
        for (int i=0;i<features;++i) {
            for(int j=0;j<=i;++j) ata[i][j] += x[i]*x[j];
            ata[i][features] += x[i]*value;
        }
        ++count;
    }
    Feature solve() {
        Feature f{};
        if (!count) return f;
        for (int i=0;i<features;++i) {
            ata[i][i]+= 64.0+count*0.001;
            for (int j=0;j<i;++j) ata[j][i]=ata[i][j];
        }
        for (int i=0;i<features;++i) {
            double scale=1/ata[i][i];
            for (int j=i;j<=features;++j) ata[i][j]*=scale;
            for (int j=0;j<features;++j) if (j!=i) {
                const double v=ata[j][i];
                for (int k=i;k<=features;++k) ata[j][k]-=v*ata[i][k];
            }
        }
        for (int i=0;i<features;++i) {
            double v=clamp(ata[i][features]*512.,-2047.,2047.);
            f[i]=int(v+(v>0 ? .5 : -.5));
        }
        return f;
    }
};

template<class IO> Filters coefficients(IO& io, const Plane& y, const Plane& mc, bool inter) {
    Filters filters{};
    if constexpr (IO::encoding) {
        std::vector<Statistics> normal(classes);
        for(int r=0;r<y.h;++r)
            for (int x=0;x<y.w;++x) {
                Row obs=observe(y,mc,x,r,inter);
                normal[obs.group].add(obs,y.row(r)[x]);
            }
        for (int i=0;i<classes;++i) filters[i]=normal[i].solve();
    }
    for (auto& f:filters) for (int& c:f) {
        if (io.bit(3500,c!=0)) c=sign(io,3501,magnitude(io,3510,std::abs(c)),c);
        require(std::abs(c)<=2047,"invalid linear coefficient");
    }
    return filters;
}

template<class IO> void samples(IO& io, Plane& out, const Plane* y, const Plane& mc,
                                bool inter, bool chroma, int bound, bool mixed,
                                const Filters& filters, bool compact=false) {
    // A zero bound selects the original reversible syntax. Otherwise
    // round to the nearest multiple of 2*bound, ties toward zero: the
    // central cell has 2*bound+1 levels, with more mass on zero.
    const int stride = bound ? 2*bound : 1;
    std::vector<int> error(out.w+2,0),trace(compact?out.w+2:0,0);
    for (int r=0;r<out.h;++r) {
        int west=0,nw=0,tw=0,tnw=0;
        for(int x=0;x<out.w;++x) {
            auto obs=observe(out,mc,x,r,inter);
            int prediction=512*obs.base;
            for(int k=0;k<features;++k)
                prediction += obs.x[k]*filters[obs.group][k];
            prediction = clamp(prediction,0,255*512);
            const int p=(prediction+256)>>9, frac=prediction-512*p;
            int delta=0;
            if constexpr (IO::encoding) {
                const int d=y->row(r)[x]-p;
                delta=((std::abs(d)+(stride-1)/2)/stride)*(d<0?-1:1);
            }
            const int north=error[x+1];
            const int a=min(11,log2p(2*(west+north)+nw+error[x+2]));
            const int spatial=min(7,log2p(obs.spatial));
            const int temporal=inter ? min(7,log2p(obs.temporal)) : 7;
            const int ctx = 4096 + (((int(chroma)*12 + a)*8+spatial)*8+temporal)*16;
            const int frac_bin=std::abs(frac) >= 128;
            if (mixed) {
                // Measure temporal agreement in the residual lattice rather
                // than raw sample units. B=0 reproduces the GAL7 contexts.
                const int dm=inter?mc.row(r)[x]-p:0;
                const int dmc=((std::abs(dm)+(stride-1)/2)/stride)*(dm<0?-1:1);
                const int feature=min(3,std::abs(frac)>>6);
                const int phase=min(x&7,7-(x&7))*4+min(r&7,7-(r&7));
                const int motion=min(7,log2p(std::abs(dmc)));
                // W, N, NW and NE are causal in raster order. The two
                // masks describe exact temporal matches and correction
                // direction relative to the fractional prediction.
                int neighborhood=0,agreeing=0;
                for(int j=0;j<4;++j) {
                    int d=obs.x[11+j]-obs.x[10];
                    neighborhood+=int(std::abs(d)<=bound)<<j;
                    agreeing+=int((d<0)!=(frac<0))<<j;
                }
                // GAL10 adds signed residual history, causal gradients
                // and edge strength. Reflect signs around the fractional
                // prediction to share evidence across edge polarities.
                array<int,8> add{};
                if(compact) {
                    const int dir=frac>=0 ? 1 : -1;
                    const int tn=trace[x+1],tne=trace[x+2];
                    auto q=[&](int v){ return int(dir*v>0)+2*int(v==0); };
                    const int ms=min(3,motion);
                    const int e=min(3,spatial/2);
                    const int t=min(3,temporal/2);
                    int w=obs.x[0]+obs.base,n=obs.x[1]+obs.base;
                    int nw0=obs.x[2]+obs.base,ne=obs.x[3]+obs.base;
                    auto q5=[&](int v){ return clamp(dir*v,-2,2)+2; };
                    add[0]=12600+(((q(tw)*3+q(tn))*3+q(tnw))*3+q(tne))*4+feature;
                    add[1]=13000+((q(w-p)*3+q(n-p))*3+q(nw0-p))*4+feature;
                    add[2]=13200+((q(w+n-nw0-p)*3+q(n+ne-2*p))*4+ms)*4+feature;
                    add[3]=13400+((q5(w-nw0-n+ne)*4+e)*4+t)*4+feature;
                    add[4]=13800+((q5(dmc)*4+e)*4+t)*4+feature;
                    add[5]=14200+((q5(tw+tn-tnw)*4+e)*4+t)*4+feature;
                    add[6]=14600+(min(7,log2p(west))*8+min(7,log2p(north)))*8+temporal;
                    add[7]=15200+((min(7,log2p(std::abs(w-p)+std::abs(n-p)))*8+temporal)*4+ms)*4+feature;
                }
                auto code=[&](int type,bool val,int magnitude_value=0) {
                    int near=int(!west)+2*int(!north);
                    if(type==2) near=int(std::abs(dmc)==magnitude_value)+2*int(magnitude_value==1);
                    const int edge=int(obs.x[0]+obs.base==p)+2*int(obs.x[1]+obs.base==p)
                                    +4*int(std::abs(dmc)==magnitude_value);
                    return io.model.blend.predict(io,val,type+(bound?3:0),int(chroma),a,spatial,temporal,
                                             feature,obs.group,phase,motion,(dmc<0)!=(frac<0),near,
                                             neighborhood,agreeing,edge,add);
                };
                if (code(0,delta!=0)) {
                    int v=1;
                    if (code(1,std::abs(delta)>1)) {
                        if (compact) {
                            // Code the first three exponential-Golomb prefix
                            // decisions with the online model. Share the
                            // sparse tail and suffix over neighboring scales.
                            const int value=max(0,std::abs(delta)-1);
                            const int pooled=4096+(int(chroma)*12+a)*64;
                            int bits=0;
                            while (bits<3 && code(bits+3,value>=(2<<bits))) ++bits;
                            while (bits>=3 && bits<7 && io.bit(pooled+bits,value>=(2<<bits))) ++bits;
                            int m=1;
                            for(int b=bits-1;b>=0;--b)
                                m=2*m+io.bit(pooled+bits*8+b,(value>>b)&1);
                            v+=m;
                        } else v+=magnitude(io,ctx+2,std::abs(delta)-1);
                    }
                    require(v<256,"sample residual out of range");
                    bool negative=code(2,(delta<0)!=(frac<0),v);
                    delta=(negative!=(frac<0))?-v:v;
                }
            } else if (io.bit(ctx+frac_bin,delta!=0)) {
                const int v=magnitude(io,ctx+2,std::abs(delta));
                require(v<256,"sample residual out of range");
                bool negative=io.bit(ctx+13+frac_bin,(delta<0) != (frac<0));
                delta=(negative != (frac<0)) ? -v : v;
            }
            const int reconstructed=p+delta*stride;
            require(reconstructed>=-bound && reconstructed<=255+bound,"sample out of range");
            out.row(r)[x]=Byte(clamp(reconstructed,0,255));
            if(compact) { tnw=trace[x+1]; tw=trace[x+1]=delta; }
            nw=north;
            west=error[x+1]=std::abs(delta);
        }
    }
}

// GAL10 prices a bank of prediction filters for an entire plane. A
// previous bank is retained in coding order, not display order. The
// first candidate costs a mode symbol alone; others pool the training
// data by activity, temporal agreement or both before signaling deltas.
using History = array<Filters,3>;
using Normals = std::vector<Statistics>;
constexpr int precision=4;
// The observation group packs scale, motion and phase in two bits each.
// Mode zero inherits. Other modes index one, four, four, 16 or 64 fits.
constexpr int masks[] = {0, 0, 48, 12, 60, 63};

Normals moments(const Plane& y,const Plane& mc,bool inter) {
    Normals normal(classes);
    for (int r=0;r<y.h;++r) for(int x=0;x<y.w;++x) {
        const auto obs=observe(y,mc,x,r,inter);
        normal[obs.group].add(obs,y.row(r)[x]);
    }
    return normal;
}

Filters pool(const Normals& normal,int mask,bool inter) {
    Normals merged(classes);
    for (int g=0;g<classes;++g) {
        auto& dst=merged[g & mask];
        const auto& src=normal[g];
        dst.count+=src.count;
        for(int i=0;i<features;++i)
            for(int k=0;k<=features;++k)
                dst.ata[i][k]+=src.ata[i][k];
    }
    Filters f{};
    for(int g=0;g<classes;++g) if(merged[g].count) {
        auto fit=merged[g].solve();
        for(int i=0;i<(inter?features:10);++i)
            f[g][i]=clamp(signed_div(fit[i],precision),-2047/precision,2047/precision)*precision;
    }
    return f;
}

template<class IO> Filters signal_bank(IO& io,const Filters& last,bool inter,
                                       int choice, const Filters& fit) {
    int mode=0;
    while(mode<5 && io.bit(3690+mode,choice>mode)) ++mode;
    if (!mode) return last;
    const int mask=masks[mode];
    Filters next{};
    for (int g=0;g<classes;++g) {
        if ((g&mask)!=g) {
            next[g]=next[g&mask];
            continue;
        }
        if (!inter && (g&12)!=(mask&12)) continue;
        for(int i=0;i<(inter?features:10);++i) {
            const int base=last[g][i]/precision;
            int d=fit[g][i]/precision-base;
            if (io.bit(3700+i,d!=0))
                d=sign(io,3720+i,magnitude(io,3740,std::abs(d)),d);
            else d=0;
            require(std::abs(base+d)<=2047/precision,"compact coefficient out of range");
            next[g][i]=precision*(base+d);
        }
    }
    return next;
}

template<class IO> void plane_code(IO& io, Plane& out, const Plane* y, const Plane& mc,
                                   bool inter, bool chroma, int bound, bool mixed, Filters* bank) {
    if (!bank) {
        auto f=coefficients(io,y ? *y : out,mc,inter);
        samples(io,out,y,mc,inter,chroma,bound,mixed,f);
        return;
    }
    int choice=0;
    Filters winner{};
    if constexpr (IO::encoding) {
        auto normal=moments(*y,mc,inter);
        size_t best=std::numeric_limits<size_t>::max();
        for (int mode=0;mode<=5;++mode) {
            // Intra samples have a single temporal class, so these
            // modes duplicate the single and scale-only partitions.
            if (!inter && (mode==3 || mode==4)) continue;
            auto proposal=mode ? pool(normal,masks[mode],inter) : Filters{};
            Models m=io.model;
            Writer trial(m);
            trial.low=io.low;
            trial.range=io.range;
            trial.run=io.run;
            trial.pending=io.pending;
            auto f=signal_bank(trial,*bank,inter,mode,proposal);
            // Every candidate reconstructs the same original samples.
            // No trial changes the prediction or entropy state of another.
            samples(trial,out,y,mc,inter,chroma,0,true,f,true);
            // Terminating the range coder adds the pending run plus a
            // constant number of bytes, independent of the proposal.
            const size_t price=trial.data.size()+trial.run;
            if (price<best) { best=price; choice=mode; winner=proposal; }
        }
    }
    *bank=signal_bank(io,*bank,inter,choice,winner);
    samples(io,out,y,mc,inter,chroma,0,true,*bank,true);
}

template<class IO> void picture(IO& io, Picture& cur, const Picture* src,
                                const Picture* prev, const Picture* next, int da, int db,
                                bool quarter, int bound, bool mixed, History* history,
                                bool gradients=false) {
    const int width=cur.p[0].w, height=cur.p[0].h;
    Picture mc(width,height);
    if (prev) {
        QuarterPair pair(prev, next, quarter, history!=nullptr);
        Motion global;
        if constexpr (IO::encoding) {
            auto v=global_motion(src->p[0],prev->p[0]);
            global.a={v[0],v[1]};
            if (next) {
                auto b=global_motion(src->p[0],next->p[0]);
                global.b={b[0],b[1]};
            }
        }
        std::vector<Motion> last((width+15)/16);
        for (int r=0; r<height; r+=16) {
            Motion left;
            for (int x=0; x<width; x+=16) {
                int i=x/16;
                const Motion up=last[i],ur=last[min(i+1,int(last.size())-1)];
                Motion pred;
                if (!r) pred=left;
                else if (!i) pred=up;
                else {
                    pred.a=med(left.a,up.a,ur.a);
                    pred.b=med(left.b,up.b,ur.b);
                }
                Motion mv;
                if constexpr (IO::encoding) {
                    mv = quarter ? pair.choose(src->p[0],x,r,pred,global,da,db,gradients)
                                 : select_motion(src->p[0],cur.p[0],prev,next,x,r,pred,global,3,da,db);
                    if (mv.mode<5) mv={5,{},{}};
                }
                mv=motion_code(io,pred,mv,true,next!=nullptr,da,db,0);
                require(mv.mode>=5,"bad lossless mode");
                last[i]=left=mv;
                for (int p=0;p<3;++p) {
                    const int n=p?8:16, bx=x/(p?2:1), by=r/(p?2:1);
                    Block block;
                    if (quarter) pair.project(block,bx,by,p,mv);
                    else if (p) projection<8>(block,cur.p[p],bx,by,prev,next,p,mv);
                    else projection<16>(block,cur.p[p],bx,by,prev,next,p,mv);
                    for (int j=0;j<n;++j)
                        std::memcpy(mc.p[p].row(by+j)+bx,block.data()+16*j,n);
                }
            }
        }
    }
    for (int p=0;p<3;++p)
        plane_code(io,cur.p[p],src?&src->p[p]:nullptr,mc.p[p],prev!=nullptr,p!=0,next?bound:0,mixed,
                   history?&(*history)[p]:nullptr);
}

// A shortest path through possible display-time anchor positions. Score a
// candidate edge by sampling motion-compensated errors of the endpoint
// and each of its recursive interior pictures. Originals are used only as
// estimates during search. GAL6 codes anchors exactly; intermediate
// references used by the actual codec are always reconstructions.
// The decoder gets the chosen intervals, not these estimates.
std::vector<Byte> anchors(std::istream& in, int w, int h, int n) {
    std::vector<Byte> path(n);
    if (n < 3 || w*h < 16384) {
        for(int i=0; i<n-1; i+=4) path[i]=Byte(min(4,n-1-i));
        return path;
    }
    std::vector<Picture> frames;
    array<HalfGrid,5> grids;
    for(int i=0; i<5; ++i) frames.emplace_back(w,h);
    auto pic = [&](int t) -> Picture& { return frames[t%5]; };
    auto score = [&](int t, int l, int r) -> std::int64_t {
        const auto& src=pic(t).p[0];
        QuarterPair pair(&pic(l),r<0?nullptr:&pic(r),false);
        // Borrow the cached subpixel grids for this trial.
        std::swap(pair.a,grids[l%5]);
        if (r>=0) std::swap(pair.b,grids[r%5]);
        auto shift = [&](int t0) {
            auto v=global_motion(src,pic(t0).p[0]);
            return Vec{v[0],v[1]};
        };
        Motion global{5,shift(l),r<0?Vec{}:shift(r)};
        Motion pred{5,global.a+global.a,global.b+global.b};
        std::int64_t total=0;
        int nx=min(16,w/16), ny=min(12,h/16);
        for(int j=0;j<ny;++j) for(int i=0;i<nx;++i) {
            int x=((2*i+1)*(w/16)/(2*nx))*16;
            int y=((2*j+1)*(h/16)/(2*ny))*16;
            auto mv=pair.choose(src,x,y,pred,global,t-l,r<0?1:r-t);
            Block mc;
            pair.project(mc,x,y,0,mv);
            int spatial=0, temporal=0;
            for(int v=1;v<16;++v) for(int u=1;u<16;++u) {
                auto px=src.row(y+v)+x+u;
                spatial+=log2p(std::abs(px[0]-px[-1]-px[-src.stride]+px[-src.stride-1]));
                temporal+=log2p(std::abs(px[0]-mc[16*v+u]));
            }
            total += min(temporal,spatial+56);
        }
        std::swap(pair.a,grids[l%5]);
        if (r>=0) std::swap(pair.b,grids[r%5]);
        return total;
    };
    std::vector<std::int64_t> best(n), middle(n);
    std::vector<int> parent(n);
    in.seekg(0);
    for(int t=0;t<n;++t) {
        pic(t).read(in);
        grids[t%5].make(pic(t).p[0]);
        if(!t) continue;
        if(t>=2) middle[t]=score(t-1,t-2,t);
        best[t]=std::numeric_limits<std::int64_t>::max();
        for(int d=min(t,4);d>=1;--d) {
            auto bits=best[t-d]+score(t,t-d,-1);
            if(d>=2) bits+=middle[t];
            if(d>=3) bits+=score(t-2,t-d,t);
            if(d==4) bits+=middle[t-2];
            if(bits<best[t]) {
                best[t]=bits;
                parent[t]=t-d;
            }
        }
    }
    for(int t=n-1;t>0;t=parent[t]) path[parent[t]]=Byte(t-parent[t]);
    return path;
}
} // namespace exact

// GAL12: fit display-only temporal restoration. The window contains
// unmodified GAL11 reconstructions, never the filtered display pixels.
// Search uses only integer operations at both ends of the bitstream.
namespace post {
Plane project(const Plane& src,const Plane& ref) {
    // Use half-pel seeds from reconstructed luma. Refine at quarter
    // then eighth precision; tie-breaking follows integer search order.
    Plane out(src.w,src.h);
    auto g=global_motion(src,ref);
    Vec global{g[0],g[1]};
    Seeds seed;
    seed.fit(src,ref,global);
    std::vector<Vec> up((src.w+15)/16);
    for(int y=0;y<src.h;y+=16) {
        Vec left;
        for(int x=0;x<src.w;x+=16) {
            Vec extra=seed.get(x,y);
            Vec est=x&&y?med(left,up[x/16],extra):x?left:up[x/16];
            auto base=search(src,ref,x,y,est,global,2,&extra).mv;
            left=up[x/16]=base;
            Vec win{4*base.x,4*base.y};
            int best=1<<30;
            Block b{},chosen{};
            auto trial=[&](Vec mv) {
                exact::fine_sample<16>(b,ref,x,y,mv);
                int d=sad16(b.data(),16,src.row(y)+x,src.stride);
                if(d>=best) return;
                best=d;win=mv;chosen=b;
            };
            trial(win);
            for(int d:{2,1}) {
                Vec c=win;
                for(int k=-1;k<=1;++k) for(int j=-1;j<=1;++j)
                    if(k || j) trial(c+Vec{d*j,d*k});
            }
            for(int j=0;j<16;++j) std::memcpy(out.row(y+j)+x,chosen.data()+j*16,16);
        }
    }
    return out;
}
// Per guide: three clipped prediction differences, two local
// averages and four high-frequency residuals. Eight spatial terms
// on the current reconstruction complete the predictor.
constexpr int terms=44;
using VecF=array<int,terms>;
VecF extract(const Plane& target,const array<Plane,4>& src,int x,int y,int& cls) {
    auto px=target.row(y)+x;
    int s=target.stride;
    int p=*px;
    int edge=std::abs(px[-1]-px[1])+std::abs(px[-s]-px[s]);
    int l=px[-1]+px[1]+px[-s]+px[s]-4*p;
    int diag=px[-s-1]+px[-s+1]+px[s-1]+px[s+1]-4*p;
    auto clip=[](int v,int t=4){return clamp(v,-t,t);};
    VecF f{};
    int agg=0;
    for(int i=0;i<4;++i) {
        auto q=src[i].row(y)+x;
        int d=*q-p;
        int lap=q[-1]+q[1]+q[-s]+q[s]-4*int(*q);
        int di=q[-s-1]+q[1-s]+q[s-1]+q[s+1]-4*int(*q);
        int sm=lap-l+4*d;
        int sd=di-diag+4*d;
        f[i*9+0]=clip(d,2); f[i*9+1]=clip(d,6); f[i*9+2]=clip(d,24);
        f[i*9+3]=clip(sm,28);
        f[i*9+4]=clip(sd,40);
        f[i*9+5]=clip(lap-l,10);
        f[i*9+6]=clip(lap-l,50);
        f[i*9+7]=clip(lap,16);
        f[i*9+8]=clip(di,35);
        agg+=std::abs(d);
    }
    f[36]=clip(l,8);f[37]=clip(l,40);
    f[38]=clip(px[-1]+px[1]-2*p,20);
    f[39]=clip(px[-s]+px[s]-2*p,20);
    f[40]=clip(diag,24);
    f[41]=clip(diag,60);
    f[42]=clip(l,80);
    f[43]=1;
    // Cross two texture classes with three alignment-error classes.
    cls=(edge>9)+2*int(agg>8)+2*int(agg>26);
    return f;
}
struct Stats {
    double m[terms][terms+1]{};
    VecF w{};
    int n=0;
    void add(const VecF& f,int d) {
        ++n;
        for(int i=0;i<terms;++i) {
            for(int j=0;j<=i;++j) m[i][j]+=f[i]*f[j];
            m[i][terms]+=f[i]*d;
        }
    }
    void solve() {
        if(n<256) return;
        for(int i=0;i<terms;++i) {
            m[i][i]+=10+n*0.01;
            for(int j=0;j<i;++j) m[j][i]=m[i][j];
        }
        for(int i=0;i<terms;++i) {
            double inv=1/m[i][i];
            for(int j=i;j<=terms;++j) m[i][j]*=inv;
            for(int k=0;k<terms;++k) if(i!=k) {
                double z=m[k][i];
                for(int j=i;j<=terms;++j) m[k][j]-=z*m[i][j];
            }
        }
        for(int i=0;i<terms;++i) {
            w[i]=int(std::round(clamp(256*m[i][terms],-511.,511.)));
        }
    }
};

constexpr int groups=6;
using Bank=array<VecF,groups>;

template<class IO> void weights(IO& io,VecF& w) {
    for(int i=0;i<terms;++i) {
        int v=w[i];
        if(io.bit(100+i,v!=0)) {
            int a=magnitude(io,200+12*i,std::abs(v));
            require(a<=511,"display weight out of range");
            w[i]=sign(io,800+i,a,v);
        } else w[i]=0;
    }
}
template<class IO> void signal(IO& io,Bank& bank) {
    for(int i=0;i<groups;++i)
        if(io.bit(i,bank[i]!=VecF{})) weights(io,bank[i]);
}
int correct(int x,const VecF& f,const VecF& w) {
    int z=128;
    for(int i=0;i<terms;++i) z+=f[i]*w[i];
    return clamp(x+(z>>8),0,255);
}

class Window {
    std::vector<Picture> frames;
    size_t cursor=0;
    Models model;
    // Position i references -1, +1, -2 and +2 in display order. At
    // the ends of the stream the absent guide is the current plane.
    using Guides=array<Plane,4>;
    Guides align(const Plane& y) const {
        Guides aligned;
        for(int i=0;i<4;++i) {
            int j=int(cursor)+(i%2?1:-1)*(1+i/2);
            if(j<0 || j>=int(frames.size())) aligned[i]=y;
            else aligned[i]=project(y,frames[j].p[0]);
        }
        return aligned;
    }
    Bank fit(const Plane& r,const Plane& original,int q) const {
        const auto aligned=align(r);
        array<Stats,groups> stats{};
        const int stride=max(1,(r.w*r.h/131072)|1);
        for(int i=0;i<r.w*r.h;i+=stride) {
            int x=i%r.w,y=i/r.w,k;
            if(x<1 || y<1 || x+1>=r.w || y+1>=r.h) continue;
            const auto f=extract(r,aligned,x,y,k);
            stats[k].add(f,original.row(y)[x]-r.row(y)[x]);
        }
        for(auto& s:stats) s.solve();

        // Select on actual rounded and clipped sample errors. A second
        // sampling phase avoids selecting on the fit samples at 4K.
        array<std::int64_t,groups> gain{};
        for(int i=stride/2;i<r.w*r.h;i+=stride) {
            int x=i%r.w,y=i/r.w,k;
            if(x<1 || y<1 || x+1>=r.w || y+1>=r.h) continue;
            const auto f=extract(r,aligned,x,y,k);
            int p=r.row(y)[x],d=original.row(y)[x];
            int a=p-d,b=correct(p,f,stats[k].w)-d;
            gain[k]+=a*a-b*b;
        }
        Bank bank{};
        for(int k=0;k<groups;++k) {
            Rate price{model};
            weights(price,stats[k].w);
            if(gain[k]*stride>rd_lambda(q)*(price.bits+4)) bank[k]=stats[k].w;
        }
        return bank;
    }
    void emit(std::istream& in,std::ostream& out,std::istream* raw,int q) {
        const auto& frame=frames[cursor];
        const Plane& r=frame.p[0];
        Bank bank{};
        if(raw) {
            Picture source(r.w,r.h);
            source.read(*raw);
            bank=fit(r,source.p[0],q);
            Writer encoder(model);
            signal(encoder,bank);
            encoder.finish(out);
        } else {
            Reader decoder(model,in,8192);
            signal(decoder,bank);
            decoder.finish();
            if(bank==Bank{}) frame.write(out);
            else {
                const auto aligned=align(r);
                Plane filtered=r;
                for(int y=1;y+1<r.h;++y) for(int x=1;x+1<r.w;++x) {
                    int k;
                    auto f=extract(r,aligned,x,y,k);
                    filtered.row(y)[x]=Byte(correct(r.row(y)[x],f,bank[k]));
                }
                filtered.write(out);
                frame.p[1].write(out);
                frame.p[2].write(out);
            }
        }
        // Keep exactly two preceding pictures. Popping one old frame
        // also shifts the cursor back one position.
        if(cursor==2) frames.erase(frames.begin());
        else ++cursor;
    }
public:
    void show(const Picture& frame,std::istream& in,std::ostream& out,std::istream* raw,int q) {
        frames.push_back(frame);
        if(cursor+2<frames.size()) emit(in,out,raw,q);
    }
    void finish(std::istream& in,std::ostream& out,std::istream* raw,int q) {
        while(cursor<frames.size()) emit(in,out,raw,q);
    }
};
} // namespace post


// Re-encode the consumed syntax in parallel with the destination. Reject
// noncanonical picture bytes so unpack(repack(stream)) is byte-exact,
// not merely equivalent after decompression. Direct decode does not
// allocate output packets or require an expanded temporary file.
struct EntropyPass {
    BoundaryModel adaptive;
    Models target,verify,filters;
    int offered=0;

    void picture(Reader& input,Picture& cur,const Picture* prev,const Picture* next,
                 int da,int db,int step,int scale,bool packed,std::ostream* out) {
        adaptive.layer=!next?0:scale==14?1:scale==17?2:3;
        Writer dst(target),check(verify);
        Replay io{input,adaptive,packed,out?&dst:nullptr,out?&check:nullptr};
        picture_code(io,cur,nullptr,prev,next,da,db,step,11);
        input.finish();
        if(out) {
            for(int k=0;k<5;++k) check.flush_byte();
            require(check.data==input.data,"noncanonical input picture packet");
            dst.finish(*out);
        }
    }
    void copy_filter(std::istream& in,std::ostream& out) {
        Reader filter(filters,in,8192);
        post::Bank bank{};
        post::signal(filter,bank);
        filter.finish();
        filter.copy_packet(out);
    }
};

struct Format {
    int w, h, frames, q;
    int version = 2; // The encoder selects a profile before writing. v5: motion priors and angular intra.
    void check() const {
        require(w>0 && h>0 && !(w&1) && !(h&1) && w<=8192 && h<=8192 && U64(w)*h<=36000000,
                "dimensions must be even, at most 8192 per side and 36 MP");
        require(frames>0 && frames<=1000000, "bad frame count");
        require(q>=0 && q<=255, "quantizer must be in [0,255]");
        if (version==9 || (version>=11 && version<=14)) require(q>0,"partition search requires Q in [1,255]");
        if (version==7 || version==10) require(q==0,"adaptive entropy profile requires Q=0");
        if (version==6 || version==8) require(q>=1 && q<=16, "near-lossless bound must be in [1,16]");
    }
    bool transform() const { return q && (version<6 || version==9 || (version>=11 && version<=14)); }
    U64 frame_bytes() const { return U64(w)*h*3/2; }
    void write(std::ostream& out) const {
        const Byte b[] = {'G','A','L',Byte(version),Byte(w),Byte(w>>8),Byte(h),Byte(h>>8),
                          Byte(frames),Byte(frames>>8),Byte(frames>>16),Byte(q)};
        write_bytes(out,b,sizeof(b));
        put32(out,checksum(b,sizeof(b)));
    }
    static Format read(std::istream& in) {
        Byte b[12];
        read_bytes(in,b,sizeof(b));
        require(get32(in) == checksum(b,sizeof(b)), "header CRC mismatch");
        require(b[0]=='G' && b[1]=='A' && b[2]=='L' && (b[3]>=1 && b[3]<=14), "unsupported bitstream");
        Format f{b[4]+256*b[5],b[6]+256*b[7],b[8]+256*b[9]+65536*b[10],b[11],b[3]};
        f.check();
        return f;
    }
};

// The encoder seeks the source rather than retaining a whole GOP. A decoder
// recurses in bitstream order but emits each subtree's pictures in display order.
template<bool encode> class Sequence {
    Format f;
    std::istream& in;
    std::ostream& out;
    Models contexts;
    exact::History memory{};
    bool gradients;
    post::Window display;
    std::istream* training;
    bool transcode;
    std::unique_ptr<EntropyPass> entropy;
    void show(const Picture& p) {
        if(transcode) {
            if((f.version==12 || f.version==14) && entropy->offered++>=2)
                entropy->copy_filter(in,out);
        } else if(f.version==12 || f.version==14) display.show(p,in,out,training,f.q);
        else p.write(out);
    }
    // In a variable-duration GOP the anchor interval itself is part
    // of the range-coded, checksummed payload. No out-of-band metadata.
    template<class IO> void interval(IO& io, int& da, int* end) {
        if (!end) return;
        const int high=io.bit(165,(da-1)&2);
        const int low=io.bit(166+high,(da-1)&1);
        const int span=1+2*high+low;
        require(span<=da,"invalid anchor interval");
        *end+=span-da;
        da=span;
    }
    Picture code(int t, const Picture* prev, const Picture* next, int da, int db, int scale,
                 int* end=nullptr) {
        Picture cur(f.w,f.h);
        const int step = max(12, f.q*scale);
        if constexpr (encode) {
            in.seekg(std::streamoff(f.frame_bytes()*t));
            Picture src(f.w,f.h);
            src.read(in);
            Writer coder(contexts);
            interval(coder,da,end);
            if (f.transform()) picture_code(coder,cur,&src,prev,next,da,db,step,f.version);
            else exact::picture(coder,cur,&src,prev,next,da,db,f.version>=2,f.q,f.version>=7,
                                f.version==10?&memory:nullptr,gradients);
            coder.finish(out);
        } else {
            Reader coder(contexts,in,f.frame_bytes()*8+32768);
            if(entropy) {
                entropy->picture(coder,cur,prev,next,da,db,step,scale,f.version>=13,
                                 transcode?&out:nullptr);
                return cur;
            }
            interval(coder,da,end);
            if (f.transform()) picture_code(coder,cur,nullptr,prev,next,da,db,step,f.version);
            else exact::picture(coder,cur,nullptr,prev,next,da,db,f.version>=2,f.q,f.version>=7,
                                f.version==10?&memory:nullptr);
            coder.finish();
            // In refinement mode copy the verified base packets intact;
            // window.show interleaves one learned packet per display frame.
            if(training) coder.copy_packet(out);
        }
        return cur;
    }
    void interpolate(int lo, int hi, const Picture& left, const Picture& right) {
        if (hi-lo<2) return;
        const int mid = (lo+hi)/2;
        const int scale = hi-lo>4 ? 14 : (hi-lo>2 ? 17 : 22);
        auto frame = code(mid,&left,&right,mid-lo,hi-mid,scale);
        interpolate(lo,mid,left,frame);
        if constexpr (!encode) show(frame);
        interpolate(mid,hi,frame,right);
    }
public:
    Sequence(Format format, std::istream& input, std::ostream& output, bool use_gradients=false,
             std::istream* raw=nullptr, bool rewrite=false)
        : f(format), in(input), out(output), gradients(use_gradients), training(raw),
          transcode(rewrite) {}
    void run() {
        if constexpr (encode) {
            in.seekg(0,std::ios::end);
            require(in.tellg() >= std::streamoff(f.frame_bytes()*f.frames),"source shorter than requested");
            f.write(out);
        }
        if(transcode || f.version>=13) entropy=std::make_unique<EntropyPass>();
        if(transcode) {
            auto output_format=f;
            output_format.version+=f.version>=13?-2:2;
            output_format.write(out);
        }
        std::vector<Byte> steps;
        const bool variable=(!f.q && f.version>=4) || f.version==6 || f.version==8;
        if constexpr (encode) if (variable) steps=exact::anchors(in,f.w,f.h,f.frames);
        auto frame = code(0,nullptr,nullptr,1,1,11);
        if constexpr (!encode) show(frame);
        for (int t = 0; t < f.frames-1; ) {
            int last = min(t+(f.transform() ? 8 : 4),f.frames-1);
            if constexpr (encode) if (variable) last=t+steps[t];
            auto anchor = code(last,&frame,nullptr,last-t,1,11,variable?&last:nullptr);
            interpolate(t,last,frame,anchor);
            if constexpr (!encode) show(anchor);
            frame = std::move(anchor);
            t = last;
        }
        if constexpr (!encode) if(f.version==12 || f.version==14) {
            if(transcode) {
                for(int k=0;k<min(2,f.frames);++k) entropy->copy_filter(in,out);
            } else display.finish(in,out,training,f.q);
        }
        if constexpr (!encode) require(in.peek()==std::char_traits<char>::eof(),"trailing data");
        out.flush();
        require(bool(out),"failed to flush output");
    }
};
// Optional whole-stream search compares actual bytes for each lossless
// profile. Count in constant memory, then repeat just the winning pass.
class Counter final : public std::streambuf {
public:
    U64 bytes=0;
    std::streamsize xsputn(const char*,std::streamsize n) override {
        bytes+=n;
        return n;
    }
    int_type overflow(int_type c) override {
        if(!traits_type::eq_int_type(c,traits_type::eof())) ++bytes;
        return traits_type::not_eof(c);
    }
};
struct LosslessPlan { int version; bool gradients=false; };
LosslessPlan best_lossless(Format f, std::istream& in) {
    require(f.q==0,"encode-best is for Q=0");
    U64 best=std::numeric_limits<U64>::max();
    constexpr LosslessPlan plans[]={{10},{10,true},{7},{4},{2},{1}};
    LosslessPlan selected=plans[0];
    for(auto plan:plans) {
        if(plan.gradients && f.frames==1) continue;
        f.version=plan.version;
        Counter counter;
        std::ostream discard(&counter);
        Sequence<true>(f,in,discard,plan.gradients).run();
        if(counter.bytes<best) { best=counter.bytes; selected=plan; }
    }
    return selected;
}
int number(std::string_view v) {
    int n = 0;
    auto r = std::from_chars(v.data(),v.data()+v.size(),n);
    require(r.ec == std::errc{} && r.ptr == v.data()+v.size(),"bad integer");
    return n;
}
} // namespace gale

int main(int argc, char** argv) {
    using namespace gale;
    try {
        bool repack = argc==4 && std::string_view(argv[1])=="repack";
        bool unpack = argc==4 && std::string_view(argv[1])=="unpack";
        bool refine = argc==5 && std::string_view(argv[1])=="refine";
        bool wide = argc==8 && std::string_view(argv[1])=="encode-super";
        bool compact = argc==8 && std::string_view(argv[1])=="encode-compact";
        bool rd = argc==8 && std::string_view(argv[1])=="encode-rd";
        bool mix = argc==8 && std::string_view(argv[1])=="encode-mix";
        bool best = argc==8 && std::string_view(argv[1])=="encode-best";
        bool bounded_mix = argc==8 && std::string_view(argv[1])=="encode-near-mix";
        bool near = bounded_mix || (argc==8 && std::string_view(argv[1])=="encode-near");
        bool enc = wide || compact || rd || mix || near || best || (argc==8 && std::string_view(argv[1])=="encode");
        bool dec = argc==4 && std::string_view(argv[1])=="decode";
        if (!enc && !dec && !refine && !repack && !unpack) {
            std::cerr << "xcodec encode INPUT.yuv OUTPUT.x WIDTH HEIGHT FRAMES Q\n"
                         "xcodec encode-rd INPUT.yuv OUTPUT.x WIDTH HEIGHT FRAMES Q\n"
                         "xcodec encode-super INPUT.yuv OUTPUT.x WIDTH HEIGHT FRAMES Q\n"
                         "xcodec encode-mix INPUT.yuv OUTPUT.x WIDTH HEIGHT FRAMES 0\n"
                         "xcodec encode-compact INPUT.yuv OUTPUT.x WIDTH HEIGHT FRAMES 0\n"
                         "xcodec encode-best INPUT.yuv OUTPUT.x WIDTH HEIGHT FRAMES 0\n"
                         "xcodec encode-near INPUT.yuv OUTPUT.x WIDTH HEIGHT FRAMES BOUND\n"
                         "xcodec encode-near-mix INPUT.yuv OUTPUT.x WIDTH HEIGHT FRAMES BOUND\n"
                         "xcodec refine BASE.x OUTPUT.x ORIGINAL.yuv\n"
                         "xcodec repack BASE.x PACKED.x\n"
                         "xcodec unpack PACKED.x BASE.x\n"
                         "xcodec decode INPUT.x OUTPUT.yuv\n";
            return 2;
        }
        require(std::string_view(argv[2])!=argv[3],"input and output must differ");
        std::ifstream in(argv[2],std::ios::binary);
        require(bool(in),"cannot open input");
        auto f = enc ? Format{number(argv[4]),number(argv[5]),number(argv[6]),number(argv[7])}
                     : Format::read(in);
        if(repack) require(f.version==11 || f.version==12,"repack requires GAL11 or GAL12");
        if(unpack) require(f.version==13 || f.version==14,"unpack requires GAL13 or GAL14");
        if (wide) f.version=11;
        if (compact) f.version=10;
        if (rd) f.version=9;
        if (mix) f.version=7;
        if (near) f.version=bounded_mix?8:6;
        f.check();
        require(!std::filesystem::exists(argv[3]) || !std::filesystem::equivalent(argv[2],argv[3]),
                "input and output must differ");
        std::ifstream raw;
        if(refine) {
            require(f.version==11,"refine requires a GAL11 base");
            raw.open(argv[4],std::ios::binary|std::ios::ate);
            require(bool(raw),"cannot open original source");
            require(!std::filesystem::equivalent(argv[2],argv[4]),"base and original must differ");
            require(raw.tellg()>=std::streamoff(f.frame_bytes()*f.frames),"source shorter than requested");
            raw.seekg(0);
            require(!std::filesystem::exists(argv[3]) || !std::filesystem::equivalent(argv[4],argv[3]),
                    "original and output must differ");
            f.version=12;
        }
        bool gradients=false;
        if (best) {
            auto plan=best_lossless(f,in);
            f.version=plan.version;
            gradients=plan.gradients;
        } else if (enc && !near && !mix && !rd && !compact && !wide) f.version=f.q?5:4;
        std::ofstream out(argv[3],std::ios::binary);
        require(bool(out),"cannot open output");
        if (enc) Sequence<true>(f,in,out,gradients).run();
        else if(repack || unpack) Sequence<false>(f,in,out,false,nullptr,true).run();
        else if(refine) {
            f.write(out);
            Sequence<false>(f,in,out,false,&raw).run();
        } else Sequence<false>(f,in,out).run();
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "xcodec: " << e.what() << '\n';
        return 1;
    }
}


