#include "rainlight.hpp"

#include <algorithm>
#include <cassert>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <utility>
#include <vector>

int main(int argc, char** argv) {
    if (argc != 3) return 2;
    using namespace rainlight;
    std::ifstream asset(argv[1], std::ios::binary);
    std::vector<std::uint8_t> art((std::istreambuf_iterator<char>(asset)), {});
    assert(art.size() == assetSize);
    Scene empty({});
    Scene scene(std::move(art));
    constexpr int stride = width + 13;
    auto initial = std::vector<std::uint8_t>(stride * height * 4, 0xcc);
    auto later = initial;
    assert(!empty.render(initial.data(), stride, 0));
    assert(!scene.render(nullptr, stride, 0));
    assert(!scene.render(initial.data(), width - 1, 0));
    assert(!scene.render(initial.data(), stride, std::numeric_limits<double>::quiet_NaN()));
    assert(scene.render(initial.data(), stride, 0));
    assert(scene.render(later.data(), stride, 1.25));
    assert(initial != later);
    assert(scene.render(later.data(), stride, 0));
    assert(initial == later);
    for (int y = 0; y < height; ++y) {
        const auto* row = initial.data() + y * stride * 4;
        for (int x = 0; x < width; ++x) assert(row[4*x+3] == 255);
        assert(std::all_of(row + width*4, row + stride*4, [](std::uint8_t v) { return v == 0xcc; }));
    }
    CoverViewport viewport;
    assert(!viewport.resize(5000, 540));
    assert(viewport.resize(width, height));
    assert(viewport.blit(initial.data(), stride, later.data(), stride));
    assert(initial == later);

    // A wide, fractional scale must crop without creating any blended pixels.
    constexpr int wide = 2400, tall = 1080, wideStride = wide + 9;
    std::vector<std::uint8_t> pattern(width * height * 4);
    for (int y=0; y<height; ++y) for (int x=0; x<width; ++x) {
        auto* p = pattern.data() + (y*width+x)*4;
        p[0] = (x+y)%2 ? 9 : 237;
        p[1] = y / 3;
        p[2] = x / 4;
        p[3] = 255;
    }
    std::vector<std::uint8_t> covered(wideStride * tall * 4, 0xcc);
    assert(viewport.resize(wide, tall));
    assert(!viewport.blit(pattern.data(), width, covered.data(), wide-1));
    assert(viewport.blit(pattern.data(), width, covered.data(), wideStride));
    for (int y=0; y<tall; ++y) {
        const auto* row = covered.data() + y*wideStride*4;
        for (int x=0; x<wide; ++x) {
            assert(row[x*4] == 9 || row[x*4] == 237);
            assert(row[x*4+3] == 255);
        }
        assert(std::all_of(row+wide*4, row+wideStride*4, [](std::uint8_t v) { return v == 0xcc; }));
    }
    assert(covered[1] == 23); // Top is cropped by 69 source pixels.
    assert(covered[2] == 0);
    assert(covered[(wide-1)*4+2] == (width-1)/4);
    std::ofstream image(argv[2], std::ios::binary);
    image << "P6\n" << width << ' ' << height << "\n255\n";
    for (int y = 0; y < height; ++y) for (int x = 0; x < width; ++x) {
        image.write(reinterpret_cast<const char*>(initial.data() + (y*stride+x)*4), 3);
    }
    if (!image) return 3;
    std::cout << "Native Rainlight renders deterministic animation and covers wide viewports without filtering.\n";
}
