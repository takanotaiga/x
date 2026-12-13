// Build from the repository root:
// c++ -std=c++20 -O2 -Icodec tests/codec_global_motion_smoke.cpp -o motion-test
#include "global_motion.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <iostream>
#include <random>
#include <vector>

struct Image {
    int w, h, stride;
    std::vector<std::uint8_t> pixels;
    Image(int width, int height)
        : w(width), h(height), stride(width+13), pixels(std::size_t(stride)*h) {}
    const std::uint8_t* row(int y) const { return pixels.data()+std::size_t(stride)*y; }
};

int main() {
    std::mt19937 rng(3);
    int cases = 0;
    using Pair = std::array<int, 2>;
    for (const auto [w,h] : {Pair{127,71}, Pair{832,469}, Pair{3840,2160}}) {
        Image ref(w,h), src(w,h);
        for (auto& k : ref.pixels) k = std::uint8_t(rng());
        for (const auto shift : {Pair{0,0}, Pair{1,-1}, Pair{3,5}, Pair{-17,8},
                                 Pair{20,-19}, Pair{w/3,-h/5}, Pair{-w/2,h/7}}) {
            const auto [dx,dy] = shift;
            // Construct a translated image by sampling a replicated-border
            // reference at half-pixel resolution (no estimator helpers).
            for (int i=0; i<h; ++i) for (int j=0; j<w; ++j) {
                int sum=0;
                for (int y=0; y<=1; ++y) for (int x=0; x<=1; ++x) {
                    const int sy=std::clamp((2*(i+h)+dy+y)/2-h,0,h-1);
                    const int sx=std::clamp((2*(j+w)+dx+x)/2-w,0,w-1);
                    sum+=ref.row(sy)[sx];
                }
                src.pixels[std::size_t(i)*src.stride+j]=std::uint8_t((sum+2)/4);
            }
            const auto got=global_motion(src,ref);
            if (got!=shift) {
                std::cerr<<w<<"x"<<h<<": expected "<<dx<<","<<dy
                         <<", got "<<got[0]<<","<<got[1]<<"\n";
                return 1;
            }
            ++cases;
        }
    }
    // All translations are equally good on a constant frame; prefer zero.
    Image flat(321,219);
    if (global_motion(flat,flat)!=Pair{0,0}) return 1;
    std::cout<<cases<<" translations and flat-frame tie passed\n";
}
