#pragma once
// Integer translation search (also used during GAL12 display decoding). No information from the source container.
// The motion vector points from the current sample to the reference sample.
#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>
#include <vector>

namespace x_global_motion_detail {
struct Level {
    int w, h;
    std::vector<std::uint8_t> pixels;
    const std::uint8_t* row(int y) const { return pixels.data() + std::size_t(y) * w; }
};

template<class Plane>
Level down(const Plane& p) {
    Level r{p.w / 2, p.h / 2, {}};
    r.pixels.resize(std::size_t(r.w) * r.h);
    for (int y = 0; y < r.h; ++y) {
        const auto* a = p.row(2*y);
        const auto* b = p.row(2*y+1);
        auto* d = r.pixels.data() + std::size_t(y) * r.w;
        for (int x = 0; x < r.w; ++x)
            d[x] = std::uint8_t((a[2*x] + a[2*x+1] + b[2*x] + b[2*x+1] + 2) / 4);
    }
    return r;
}

struct Trial {
    int x = 0, y = 0;
    std::int64_t cost = std::numeric_limits<std::int64_t>::max();
};

// At integer positions the loops only read plain samples. Final half-pel
// refinement matches rounded bilinear interpolation. Restrict scores to
// the overlap, normalize by the number of samples, and cap large errors
// to keep independently moving foregrounds from dominating the fit.
template<bool Half, class Plane>
std::int64_t cost(const Plane& a, const Plane& b, int dx, int dy, int stride) {
    const int fx = Half ? (dx % 2 != 0) : 0;
    const int fy = Half ? (dy % 2 != 0) : 0;
    const int ix = Half ? (dx - fx) / 2 : dx, iy = Half ? (dy - fy) / 2 : dy;
    const int x0 = std::max(0, -ix), y0 = std::max(0, -iy);
    const int x1 = std::min(a.w, a.w - ix - fx), y1 = std::min(a.h, a.h - iy - fy);
    // Anchor the sample grid in the current picture, not in the overlap:
    // a new offset must not change every sample used by the search.
    const int xs = (x0 + stride - 1) / stride * stride;
    const int ys = (y0 + stride - 1) / stride * stride;
    if (xs >= x1 || ys >= y1) return std::numeric_limits<std::int64_t>::max();
    const auto n = std::int64_t((x1-xs+stride-1)/stride) * ((y1-ys+stride-1)/stride);
    std::int64_t sad = 0;
    for (int y = ys; y < y1; y += stride) {
        const auto* s = a.row(y);
        const auto* u = b.row(y+iy);
        const auto* v = b.row(y+iy+fy);
        for (int x = xs; x < x1; x += stride) {
            const int k = x + ix;
            int p = u[k];
            if constexpr (Half) {
                p = (u[k]+u[k+fx]+v[k]+v[k+fx]+2) / 4;
            }
            const int e = int(s[x]) - p;
            sad += std::min(32, e < 0 ? -e : e);
        }
    }
    return (sad * 65536 + n/2) / n;
}

inline bool precedes(const Trial& a, const Trial& b) {
    if (a.cost != b.cost) return a.cost < b.cost;
    return std::int64_t(a.x)*a.x + std::int64_t(a.y)*a.y
         < std::int64_t(b.x)*b.x + std::int64_t(b.y)*b.y;
}

template<class Plane>
Trial search(const Plane& a, const Plane& b, Trial coarse, bool first) {
    // Bound exhaustive work even for pathological panoramas where a
    // near-zero height prevents additional 2x2 pyramid reductions.
    const int limx = first ? std::min(64, a.w / 3) : a.w / 3;
    const int limy = first ? std::min(64, a.h / 3) : a.h / 3;
    const int step = std::max({1, std::min(a.w, a.h) / (first ? 24 : 64),
                              std::max(a.w, a.h) / 256});
    Trial best{0, 0, cost<false>(a, b, 0, 0, step)};
    if (best.cost == 0) return best;
    const int radius = 3;
    for (int y = first ? -limy : std::max(-limy, 2*coarse.y - radius);
         y <= (first ? limy : std::min(limy, 2*coarse.y + radius)); ++y) {
        for (int x = first ? -limx : std::max(-limx, 2*coarse.x - radius);
             x <= (first ? limx : std::min(limx, 2*coarse.x + radius)); ++x) {
            Trial t{x, y, cost<false>(a, b, x, y, step)};
            if (precedes(t, best)) best = t;
        }
    }
    return best;
}
} // namespace x_global_motion_detail

// Accepts any luminance plane with w, h and const uint8_t* row(int) const.
// Result units are half a pixel. Local search should also test zero and
// spatial predictors: a single translation cannot represent parallax.
template<class PlaneT>
std::array<int, 2> global_motion(const PlaneT& current, const PlaneT& reference) {
    namespace gm = x_global_motion_detail;
    if (current.w != reference.w || current.h != reference.h ||
        current.w < 2 || current.h < 2) return {0,0};
    std::vector<gm::Level> a, b;
    int w = current.w, h = current.h;
    while (std::max(w,h) > 160 && std::min(w,h) >= 32) {
        a.push_back(a.empty() ? gm::down(current) : gm::down(a.back()));
        b.push_back(b.empty() ? gm::down(reference) : gm::down(b.back()));
        w /= 2;
        h /= 2;
    }
    gm::Trial t{};
    for (std::size_t i = a.size(); i-- > 0; )
        t = gm::search(a[i], b[i], t, i+1 == a.size());
    t = gm::search(current, reference, t, a.empty());
    if (t.cost == 0) return {2*t.x,2*t.y};
    gm::Trial best{};
    const int stride = std::max(1, std::min(current.w,current.h) / 96);
    for (int y = 2*t.y-1; y <= 2*t.y+1; ++y) {
        for (int x = 2*t.x-1; x <= 2*t.x+1; ++x) {
            gm::Trial cand{x, y, gm::cost<true>(current, reference, x, y, stride)};
            if (gm::precedes(cand, best)) best = cand;
        }
    }
    return {best.x,best.y};
}
