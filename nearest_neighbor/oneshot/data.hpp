#pragma once
#include "exact_nn.hpp"
#include <random>
#include <string_view>
namespace xnn::stream {
// Uniform samples use explicit bits, not implementation-specific distributions.
struct Data {
    std::mt19937_64 rng;
    static constexpr int span = 1<<26;
    std::array<Point,16> centers;
    explicit Data(u64 seed) : rng(seed) {
        for (auto& p:centers) p={uniform()*3/4,uniform()*3/4,uniform()*3/4};
    }
    i32 uniform() { return i32(rng()>>38) - span/2; }
    i32 noise(int shift) {
        i64 s=0;
        for (int i=0;i<6;++i) s+=uniform();
        return static_cast<i32>(s / (1 << shift));
    }
    Point sample(std::string_view dist) {
        if (dist=="uniform") return {uniform(),uniform(),uniform()};
        if (dist=="clustered") {
            if (rng()%20==0) return sample("uniform");
            const auto i = rng()%centers.size();
            const auto c = centers[i];
            const int s = 5 + int(i%4);
            return {c.x+noise(s),c.y+noise(s),c.z+noise(s)};
        }
        if (dist=="skew" || dist=="skew30") {
            auto power=[&] {
                const bool wide=dist=="skew30";
                const i64 width=wide?(i64(1)<<30):span;
                i64 v=wide?i64(rng()>>34):i64(uniform())+span/2;
                v=(v*v)/width; v=(v*v)/width;
                return static_cast<i32>(wide?v-width/2:v);
            };
            return {power(),power(),power()};
        }
        if (dist=="plane") return {uniform(),uniform(),0};
        if (dist=="line") return {uniform(),2,-1};
        if (dist=="needle") return {i32(rng()%5),0,0};
        if (dist=="broad") {
            auto full=[&] { return i32(rng()>>34)+lower; };
            return {full(),full(),full()};
        }
        throw std::invalid_argument("unknown distribution");
    }
    std::vector<Point> generate(std::size_t n, std::string_view dist) {
        std::vector<Point> v(n);
        for (auto& p:v) p=sample(dist);
        return v;
    }
};

} // namespace xnn::stream
