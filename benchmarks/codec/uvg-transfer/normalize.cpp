// Two fixed UVG-VCM prefixes. No image resizing or range/transfer transform.
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using Bytes = std::vector<unsigned char>;
constexpr int width = 3840, height = 2160, size = width * height;
constexpr int frames = 2, planes = 3;

// An inference, not source metadata. Check every horizontal and vertical edge.
// Require a 4x separation in both directions, in each plane of each picture.
void endian_gate(const unsigned char* a, int frame, int plane) {
    std::uint64_t le[2]{}, be[2]{};
    for (int dir = 0; dir < 2; ++dir) {
        const int stride = dir ? width : 1;
        for (int y = dir; y < height; ++y) {
            for (int x = !dir; x < width; ++x) {
                const auto* p = a + 2*(y*width + x);
                const auto* q = p - 2*stride;
                const int d0 = p[0] - q[0], d1 = p[1] - q[1];
                le[dir] += std::abs(256*d1 + d0);
                be[dir] += std::abs(256*d0 + d1);
            }
        }
    }
    std::cout << frame << ' ' << plane << ' ' << le[0] << ' ' << be[0]
              << ' ' << le[1] << ' ' << be[1] << '\n';
    for (int d = 0; d < 2; ++d)
        if (!le[d] || 4 * le[d] >= be[d])
            throw std::runtime_error("ambiguous 16-bit source; no score");
}

void normalize(const std::string& name) {
    if (name != "WinterDrive" && name != "SyntheticCity")
        throw std::runtime_error("unexpected source");
    const int bytes = name == "WinterDrive" ? 2 : 1;
    const int unit = bytes == 2 ? 256 : 1;
    const auto input = name + ".raw", output = name + ".i420";
    if (std::filesystem::file_size(input) != std::uintmax_t(size) * frames * planes * bytes ||
        std::filesystem::exists(output))
        throw std::runtime_error("wrong input size or preexisting output");
    Bytes a(size*bytes), result;
    result.reserve(size*3);
    std::ifstream in(input, std::ios::binary);
    for (int frame = 0; frame < frames; ++frame) {
        for (int plane = 0; plane < planes; ++plane) {
            if (!in.read(reinterpret_cast<char*>(a.data()), a.size()))
                throw std::runtime_error("short input");
            if (bytes == 2) endian_gate(a.data(), frame, plane);
            const auto value = [&](int i) {
                return bytes == 2 ? a[2*i] + 256*a[2*i+1] : a[i];
            };
            const int step = plane ? 2 : 1;
            const int den = step*step*unit;
            for (int y = 0; y < height; y += step)
                for (int x = 0; x < width; x += step) {
                    const int i = y*width+x;
                    int sum = value(i);
                    if (plane)
                        sum += value(i+1) + value(i+width) + value(i+width+1);
                    result.push_back(static_cast<unsigned char>(std::min(255, (sum+den/2)/den)));
                }
        }
    }
    if (result.size() != 3*size)
        throw std::runtime_error("wrong output size");
    std::ofstream out(output, std::ios::binary);
    out.write(reinterpret_cast<const char*>(result.data()), result.size());
    out.close();
    if (!out) throw std::runtime_error("output failed");
}
} // namespace

int main(int argc, char** argv) {
    try {
        if (argc != 2) throw std::runtime_error("expected WinterDrive or SyntheticCity");
        normalize(argv[1]);
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
