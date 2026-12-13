// Gale: experimental video codec. Only C++20 and optional CPU intrinsics.
#include <algorithm>
#include <array>
#include <bit>
#include <charconv>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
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

// A byte-normalized binary range coder. Contexts adapt across pictures.
struct Models {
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
        const U32 left = (range >> 12) * model.zero[ctx];
        if (v) { low += left; range -= left; }
        else range = left;
        model.update(ctx, v);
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
        const U32 left = (range >> 12) * model.zero[ctx];
        bool v = code >= left;
        if (v) { code -= left; range -= left; }
        else range = left;
        model.update(ctx, v);
        while (range < (1u << 24)) { range <<= 8; code = code << 8 | next(); }
        return v;
    }
    void finish() const { require(cursor == data.size(), "extra frame data"); }
};

// Signed magnitude coding, with a short unary head and a binary suffix.
template<class IO> int magnitude(IO& io, int ctx, int value) {
    int bits = 0;
    while (io.bit(ctx + min(bits, 6), value >= (2 << bits))) {
        if (++bits > 13) fail("invalid magnitude");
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
    int mode = 0; // 0..4 spatial, 5 earlier, 6 later, 7 mixed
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

Estimate search(const Plane& src, const Plane& ref, int x, int y, Vec pred, Vec global, int q) {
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
template<class IO> Motion motion_code(IO& io, Motion pred, Motion m, bool a, bool b,
                                     int da, int db, int type) {
    if (!a || io.bit(1 + type, m.mode < 5)) {
        int mode = 0;
        while (mode < 4 && io.bit(8 + mode + 4 * int(a), m.mode > mode)) ++mode;
        return {mode,{},{}};
    }
    if (!b) m.mode = 5;
    else if (io.bit(24 + type,m.mode == 7)) m.mode = 7;
    else m.mode = 5 + io.bit(33 + type,m.mode == 6);
    if (m.mode != 6) m.a = vector_code(io, b ? 70 : 40, pred.a, m.a);
    if (m.mode == 7) {
        Vec mirror = temporal(m.a,-db,da);
        if (mirror != pred.b && io.bit(18, mv_penalty(m.b-mirror) <= mv_penalty(m.b-pred.b)))
            pred.b = mirror;
    }
    if (b && m.mode != 5) m.b = vector_code(io, m.mode == 7 ? 100 : 130, pred.b, m.b);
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

template<class IO>
int residual_code(IO& io, Plane& dst, const Plane* src, int x, int y, const Byte* pred,
                  bool spatial, int p, int q16, int near) {
    Coeff c{};
    int last = -1;
    int dcstep = max(12,(q16*7+4)/8);
    if constexpr (IO::encoding) {
        forward(*src, x,y,pred,c);
        for (int t = 0; t < 64; ++t) {
            int& v = c[scan[t]];
            int step = t ? q16 : dcstep;
            int bias = t ? (spatial ? step * 36 / 100 : step * 28 / 100) : step/2;
            int a = (std::abs(v)+bias)/step;
            v = v < 0 ? -a : a;
            if (a) last = t;
        }
    }
    const int base = 200 + 800 * ((p != 0)*2 + int(spatial));
    int count = 0;
    if (io.bit(base + near, last >= 0)) {
        int dc = c[0];
        if (io.bit(base + 12 + near, dc != 0)) {
            int mag = magnitude(io,base+24,std::abs(dc));
            require(mag*dcstep <= 40000, "DC coefficient out of range");
            c[0] = sign(io,base+35,mag,dc)*dcstep;
            count = 1;
        }
        int start = 1, activity = 0, ac_count = 0;
        while (start <= 63) {
            int group = min(5, int(std::bit_width(unsigned(start)))-1);
            const int stop_ctx = base + 40 + group * 6 + min(ac_count,2)*2 + (near>2);
            if ((count != 0) && !io.bit(stop_ctx,last >= start)) break;
            int pos = start;
            while (pos < 63) {
                int band = int(std::bit_width(unsigned(pos)))-1;
                int gap = min(3, pos - start);
                int sig_ctx = base + 100 + 48*band + 12*gap + min(ac_count,2)*4 + min(near/2,3);
                if (io.bit(sig_ctx,c[scan[pos]] != 0)) break;
                ++pos;
            }
            int& v = c[scan[pos]];
            int mag_ctx = base + 400 + (group*4 + min(activity,3))*12;
            int mag = magnitude(io,mag_ctx,std::abs(v));
            require(mag*q16 <= 40000, "AC coefficient out of range");
            v = sign(io,base+700,mag,v)*q16;
            activity = (activity + min(mag,8)) >> 1;
            start = pos + 1;
            ++count;
            ++ac_count;
        }
        reconstruct(dst,x,y,pred,c,ac_count != 0);
    } else {
        for (int r=0; r<8; ++r) std::memcpy(dst.row(y+r)+x,pred+r*16,8);
    }
    return count;
}

template<class IO>
void picture_code(IO& io, Picture& cur, const Picture* src, const Picture* prev,
                  const Picture* next, int da, int db, int q16) {
    int cols = (cur.p[0].w + 15)/16, rows = (cur.p[0].h + 15)/16;
    Motion global;
    if constexpr (IO::encoding) {
        if (prev) {
            auto mv = global_motion(src->p[0], prev->p[0]);
            global.a = {mv[0],mv[1]};
        }
        if (next) {
            auto mv = global_motion(src->p[0], next->p[0]);
            global.b = {mv[0],mv[1]};
        }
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
            Motion mv;
            if constexpr (IO::encoding)
                mv = select_motion(src->p[0],cur.p[0],prev,next,16*i,16*j,pred,global,
                                   (q16+8)/16,da,db);
            mv = motion_code(io, pred,mv,prev!=nullptr,next!=nullptr,da,db,type);
            left = above[i] = mv;
            int near = min(7,(recent + activity[i])/2), total = 0;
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
}

// Q0: exact sample coding. Motion is a conditioning variable, not a
// replacement for the pixels. Per-frame learned weights are transmitted;
// decoding needs only causal reconstructed pixels and integer operations.
namespace exact {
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

template<class IO> void plane_code(IO& io, Plane& out, const Plane* y, const Plane& mc,
                                   bool inter, bool chroma) {
    auto filters=coefficients(io,y ? *y : out,mc,inter);
    std::vector<int> error(out.w+2,0);
    for (int r=0;r<out.h;++r) {
        int west=0,nw=0;
        for(int x=0;x<out.w;++x) {
            auto obs=observe(out,mc,x,r,inter);
            int prediction=512*obs.base;
            for(int k=0;k<features;++k)
                prediction += obs.x[k]*filters[obs.group][k];
            prediction = clamp(prediction,0,255*512);
            const int p=(prediction+256)>>9, frac=prediction-512*p;
            int delta=0;
            if constexpr (IO::encoding) delta=y->row(r)[x]-p;
            const int north=error[x+1];
            const int a=min(11,log2p(2*(west+north)+nw+error[x+2]));
            const int spatial=min(7,log2p(obs.spatial));
            const int temporal=inter ? min(7,log2p(obs.temporal)) : 7;
            const int ctx = 4096 + (((int(chroma)*12 + a)*8+spatial)*8+temporal)*16;
            const int frac_bin=std::abs(frac) >= 128;
            if (io.bit(ctx+frac_bin,delta!=0)) {
                const int v=magnitude(io,ctx+2,std::abs(delta));
                require(v<256,"sample residual out of range");
                bool negative=io.bit(ctx+13+frac_bin,(delta<0) != (frac<0));
                delta=(negative != (frac<0)) ? -v : v;
            }
            require(p+delta>=0 && p+delta<=255,"sample out of range");
            out.row(r)[x]=Byte(p+delta);
            nw=north;
            west=error[x+1]=std::abs(delta);
        }
    }
}

template<class IO> void picture(IO& io, Picture& cur, const Picture* src,
                                const Picture* prev, const Picture* next, int da, int db) {
    const int width=cur.p[0].w, height=cur.p[0].h;
    Picture mc(width,height);
    if (prev) {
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
                    mv=select_motion(src->p[0],cur.p[0],prev,next,x,r,pred,global,3,da,db);
                    if (mv.mode<5) mv={5,{},{}};
                }
                mv=motion_code(io,pred,mv,true,next!=nullptr,da,db,0);
                require(mv.mode>=5,"bad lossless mode");
                last[i]=left=mv;
                for (int p=0;p<3;++p) {
                    const int n=p?8:16, bx=x/(p?2:1), by=r/(p?2:1);
                    Block block;
                    if (p) projection<8>(block,cur.p[p],bx,by,prev,next,p,mv);
                    else projection<16>(block,cur.p[p],bx,by,prev,next,p,mv);
                    for (int j=0;j<n;++j)
                        std::memcpy(mc.p[p].row(by+j)+bx,block.data()+16*j,n);
                }
            }
        }
    }
    for (int p=0;p<3;++p)
        plane_code(io,cur.p[p],src?&src->p[p]:nullptr,mc.p[p],prev!=nullptr,p!=0);
}
} // namespace exact

struct Format {
    int w, h, frames, q;
    void check() const {
        require(w>0 && h>0 && !(w&1) && !(h&1) && w<=8192 && h<=8192 && U64(w)*h<=36000000,
                "dimensions must be even, at most 8192 per side and 36 MP");
        require(frames>0 && frames<=1000000, "bad frame count");
        require(q>=0 && q<=255, "quantizer must be in [0,255]");
    }
    U64 frame_bytes() const { return U64(w)*h*3/2; }
    void write(std::ostream& out) const {
        const Byte b[] = {'G','A','L',1,Byte(w),Byte(w>>8),Byte(h),Byte(h>>8),
                          Byte(frames),Byte(frames>>8),Byte(frames>>16),Byte(q)};
        write_bytes(out,b,sizeof(b));
        put32(out,checksum(b,sizeof(b)));
    }
    static Format read(std::istream& in) {
        Byte b[12];
        read_bytes(in,b,sizeof(b));
        require(get32(in) == checksum(b,sizeof(b)), "header CRC mismatch");
        require(b[0]=='G' && b[1]=='A' && b[2]=='L' && b[3]==1, "unsupported bitstream");
        Format f{b[4]+256*b[5],b[6]+256*b[7],b[8]+256*b[9]+65536*b[10],b[11]};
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
    Picture code(int t, const Picture* prev, const Picture* next, int da, int db, int scale) {
        Picture cur(f.w,f.h);
        const int step = max(12, f.q*scale);
        if constexpr (encode) {
            in.seekg(std::streamoff(f.frame_bytes()*t));
            Picture src(f.w,f.h);
            src.read(in);
            Writer coder(contexts);
            if (f.q) picture_code(coder,cur,&src,prev,next,da,db,step);
            else exact::picture(coder,cur,&src,prev,next,da,db);
            coder.finish(out);
        } else {
            Reader coder(contexts,in,f.frame_bytes()*8+32768);
            if (f.q) picture_code(coder,cur,nullptr,prev,next,da,db,step);
            else exact::picture(coder,cur,nullptr,prev,next,da,db);
            coder.finish();
        }
        return cur;
    }
    void interpolate(int lo, int hi, const Picture& left, const Picture& right) {
        if (hi-lo<2) return;
        const int mid = (lo+hi)/2;
        const int scale = hi-lo>4 ? 14 : (hi-lo>2 ? 17 : 22);
        auto frame = code(mid,&left,&right,mid-lo,hi-mid,scale);
        interpolate(lo,mid,left,frame);
        if constexpr (!encode) frame.write(out);
        interpolate(mid,hi,frame,right);
    }
public:
    Sequence(Format format, std::istream& input, std::ostream& output)
        : f(format), in(input), out(output) {}
    void run() {
        if constexpr (encode) {
            in.seekg(0,std::ios::end);
            require(in.tellg() >= std::streamoff(f.frame_bytes()*f.frames),"source shorter than requested");
            f.write(out);
        }
        auto frame = code(0,nullptr,nullptr,1,1,11);
        if constexpr (!encode) frame.write(out);
        for (int t = 0; t < f.frames-1; ) {
            int last = min(t+(f.q ? 8 : 4),f.frames-1);
            auto anchor = code(last,&frame,nullptr,last-t,1,11);
            interpolate(t,last,frame,anchor);
            if constexpr (!encode) anchor.write(out);
            frame = std::move(anchor);
            t = last;
        }
        if constexpr (!encode) require(in.peek()==std::char_traits<char>::eof(),"trailing data");
        out.flush();
        require(bool(out),"failed to flush output");
    }
};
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
        bool enc = argc==8 && std::string_view(argv[1])=="encode";
        bool dec = argc==4 && std::string_view(argv[1])=="decode";
        if (!enc && !dec) {
            std::cerr << "xcodec encode INPUT.yuv OUTPUT.x WIDTH HEIGHT FRAMES Q\n"
                         "xcodec decode INPUT.x OUTPUT.yuv\n";
            return 2;
        }
        require(std::string_view(argv[2])!=argv[3],"input and output must differ");
        std::ifstream in(argv[2],std::ios::binary);
        require(bool(in),"cannot open input");
        auto f = enc ? Format{number(argv[4]),number(argv[5]),number(argv[6]),number(argv[7])}
                     : Format::read(in);
        f.check();
        std::ofstream out(argv[3],std::ios::binary);
        require(bool(out),"cannot open output");
        if (enc) Sequence<true>(f,in,out).run();
        else Sequence<false>(f,in,out).run();
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "xcodec: " << e.what() << '\n';
        return 1;
    }
}

