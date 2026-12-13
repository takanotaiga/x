// L1 lab: reversible seam transform only. No model or image data.
#pragma once
#include <array>
#include <cstdint>
#include <stdexcept>

namespace lap {
using Wide = std::int64_t;
using Tile = std::array<int,256>;
constexpr int coeff_limit = 1 << 20;
constexpr int idct_limit = 16*coeff_limit;

constexpr Wide half(Wide v) { return (v-(v<0))/2; }
constexpr Wide rnd(Wide v) { return (v+(v<0?-512:512))/1024; }

// Midpoints stay fixed, including parity. The three difference
// shears are palindromic; reversing them changes only their signs.
inline void line(int* p,int stride,bool undo) {
    const Wide a=p[0], b=p[stride], c=p[2*stride], d=p[3*stride];
    Wide u=c-b, v=d-a;
    const Wide m0=b+half(u), m1=a+half(v), s=undo?-1:1;
    u+=s*rnd(242*v);
    v-=s*rnd(458*u);
    u+=s*rnd(242*v);
    p[stride]=static_cast<int>(m0-half(u));
    p[2*stride]=static_cast<int>(m0-half(u)+u);
    p[0]=static_cast<int>(m1-half(v));
    p[3*stride]=static_cast<int>(m1-half(v)+v);
}

// For |samples| <= M, M>=8, each axis has |u|,|v|<=2M
// initially and <3.5M+2 after the shears. Using unchanged
// midpoints gives reconstructed magnitudes <=3M per axis.
// Even with 16*2^20 at input to the inverse, 9M fits in int32.
inline void apply(Tile& tile,bool undo) {
    static_assert(sizeof(int)>=4);
    const int limit=undo?idct_limit:255*16;
    for(int v:tile)
        if(v < -limit || v>limit) throw std::range_error("L1 sample out of range");
    for(int pass=0;pass<2;++pass) {
        const bool vertical=(pass!=0)!=undo;
        for(int i=0;i<16;++i)
            line(tile.data()+(vertical?96+i:16*i+6),vertical?16:1,undo);
    }
}
} // namespace lap
