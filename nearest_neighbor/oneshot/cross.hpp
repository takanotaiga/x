#pragma once
#include "exact_nn.hpp"
#include <span>
namespace cross {
using xnn::Hit;
using xnn::Point;
using Sites=std::vector<Point>;
struct Kernel {
    const char* isa;
    const char* name;
    Hit (*solve)(const Sites&,Point);
};
std::span<const Kernel> kernels2();
std::span<const Kernel> kernels512();
} // namespace cross
