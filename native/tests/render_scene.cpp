#include "rainlight.hpp"
#include "game.hpp"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <string>
#include <utility>
#include <vector>

int main(int argc, char** argv) {
    if (argc != 3) return 2;
    using namespace rainlight;
    std::ifstream asset(argv[1], std::ios::binary);
    std::vector<std::uint8_t> art((std::istreambuf_iterator<char>(asset)), {});
    assert(art.size() == assetSize);
    Game game;
    game.setTerrain(art.data() + width*height*4);
    game.reset();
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
    // The pattern is unique per source pixel (rand-like) so any column mixup,
    // run coalescing mistake, or blended output becomes a byte-level mismatch.
    constexpr int wide = 2400, tall = 1080, wideStride = wide + 9;
    std::vector<std::uint8_t> pattern(width * height * 4);
    std::uint32_t lcg = 0x600d1e5u;
    auto nextByte = [&lcg]() {
        lcg = lcg * 1664525u + 1013904223u;
        return static_cast<std::uint8_t>(lcg >> 24);
    };
    for (int y=0; y<height; ++y) for (int x=0; x<width; ++x) {
        auto* p = pattern.data() + (y*width+x)*4;
        p[0] = nextByte();
        p[1] = nextByte();
        p[2] = nextByte();
        p[3] = 255;
    }
    std::vector<std::uint8_t> covered(wideStride * tall * 4, 0xcc);
    assert(viewport.resize(wide, tall));
    assert(!viewport.blit(pattern.data(), width, covered.data(), wide-1));
    assert(viewport.blit(pattern.data(), width, covered.data(), wideStride));
    // Reference: nearest-sample each output pixel independently, exactly as the
    // documented mapping defines it, then demand byte-identity with the blit.
    const double zoom = std::max(double(wide)/width, double(tall)/height);
    const double cropX = (width-wide/zoom)*.5;
    const double cropY = (height-tall/zoom)*.64;
    for (int y=0; y<tall; ++y) {
        const auto* row = covered.data() + y*wideStride*4;
        for (int x=0; x<wide; ++x) {
            const int sx = std::clamp(static_cast<int>(std::floor((x+.5)/zoom+cropX)), 0, width-1);
            const int sy = std::clamp(static_cast<int>(std::floor((y+.5)/zoom+cropY)), 0, height-1);
            const auto* ref = pattern.data() + (std::size_t(sy)*width+sx)*4;
            assert(std::memcmp(row+x*4, ref, 4) == 0);
        }
        assert(std::all_of(row+wide*4, row+wideStride*4, [](std::uint8_t v) { return v == 0xcc; }));
    }

    // An unaligned output pointer must produce the identical pixels (byte-store path).
    {
        std::vector<std::uint8_t> aligned(wideStride * tall * 4 + 4, 0xcc);
        std::uint8_t* shifted = aligned.data() + 1; // odd address => not 4-byte aligned
        assert(viewport.blit(pattern.data(), width, shifted, wideStride));
        for (int y=0; y<tall; ++y) {
            const auto* row = shifted + std::size_t(y)*wideStride*4;
            for (int x=0; x<wide; ++x) {
                const int sx = std::clamp(static_cast<int>(std::floor((x+.5)/zoom+cropX)), 0, width-1);
                const int sy = std::clamp(static_cast<int>(std::floor((y+.5)/zoom+cropY)), 0, height-1);
                const auto* ref = pattern.data() + (std::size_t(sy)*width+sx)*4;
                assert(std::memcmp(row+x*4, ref, 4) == 0);
            }
        }
    }
    // At 2× with the original aspect ratio, the centered crop uses the middle half.
    assert(viewport.resize(width, height, 2, .5, .5));
    assert(viewport.blit(pattern.data(), width, later.data(), stride));
    for (int y=0; y<height; ++y) for (int x=0; x<width; ++x) {
        const auto* expected = pattern.data() + (((height+2*y+1)/4)*width+(width+2*x+1)/4)*4;
        assert(std::memcmp(later.data()+(y*stride+x)*4, expected, 4) == 0);
    }
    assert(viewport.resize(width, height, 2, 0, 1));
    assert(viewport.blit(pattern.data(), width, later.data(), stride));
    assert(std::memcmp(later.data(), pattern.data()+height/2*width*4, 4) == 0);
    assert(!viewport.resize(width, height, 5, .5, .5));
    assert(viewport.resize(width, height, 1, 0, 1));
    assert(viewport.blit(initial.data(), stride, later.data(), stride));
    assert(initial == later);

    // Inspect a deterministic three-shot strip: spawn, walking after lighting
    // the west beacon, then airborne. Also verify reduced motion dims ambience
    // without freezing the player or losing opaque output/row padding.
    std::ofstream image(argv[2], std::ios::binary);
    image << "P6\n" << width/2 << ' ' << height/2*3 << "\n255\n";
    double now = 0;
    const auto step = [&](GameInput input, int frames) {
        for (int i=0; i<frames; ++i) {
            game.step(input, 1.0/60);
            input.jumpPressed = false;
            now += 1.0/60;
        }
    };
    for (int shot=0; shot<3; ++shot) {
        if (shot == 1) step({-1}, 42);
        if (shot == 2) step({1,true,true}, 15);
        assert(scene.renderGame(later.data(), stride, now, game, false));
        assert(scene.renderGame(initial.data(), stride, now, game, false));
        assert(initial == later);
        if (shot == 1) assert(game.beacons()[0].lit && game.player().grounded);
        if (shot == 2) assert(!game.player().grounded);
        assert(scene.renderGame(initial.data(), stride, now, game, true));
        assert(initial != later);
        for (int y=0; y<height; ++y) {
            const auto* row = later.data() + std::size_t(y)*stride*4;
            for (int x=0; x<width; ++x) {
                assert(row[x*4+3] == 255);
                if (x%2 == 0 && y%2 == 0) image.write(reinterpret_cast<const char*>(row+x*4), 3);
            }
            assert(std::all_of(row+width*4, row+stride*4, [](std::uint8_t v) { return v == 0xcc; }));
        }
    }
    if (!image) return 3;

    // Review the full-distance gait, air poses, and landing at native sprite scale.
    // Capture the first frame of each gait key as Veyr crosses the bank.
    constexpr int tileW = 216, tileH = 198, columns = 4, frames = 12;
    std::vector<char> sheet(tileW*tileH*frames*3);
    game.reset();
    now = 0;
    const auto capture = [&](int frame) {
        assert(scene.renderGame(later.data(), stride, now, game, true));
        const auto& p = game.player();
        const int left = std::clamp(int(std::round(p.x*scale)) - tileW/2, 0, width-tileW);
        const int top = std::clamp(int(std::round(p.y*scale)) - tileH + 8, 0, height-tileH);
        for (int y=0; y<tileH; ++y) for (int x=0; x<tileW; ++x) {
            const auto from = (std::size_t(top+y)*stride + left+x)*4;
            const auto to = ((frame/columns*tileH+y)*columns*tileW + frame%columns*tileW+x)*3;
            std::memcpy(sheet.data()+to, later.data()+from, 3);
        }
    };
    int captured = 0;
    for (int frame=0; frame<60 && captured<8; ++frame) {
        step({1}, 1);
        if (game.player().grounded && game.player().vx > 3 && game.player().walkFrame == captured)
            capture(captured++);
    }
    assert(captured == 8);
    step({1,true,true}, 9);
    assert(!game.player().grounded && game.player().vy < 0);
    capture(8);
    step({1,true}, 19);
    assert(!game.player().grounded && game.player().vy > 0);
    capture(9);
    for (int frame=0; frame<30 && !game.player().grounded; ++frame) step({1,true}, 1);
    assert(game.player().grounded && game.player().landImpact > .6);
    capture(10);
    step({1}, 9);
    capture(11);
    std::ofstream motion(std::string(argv[2])+".motion.ppm", std::ios::binary);
    motion << "P6\n" << tileW*columns << ' ' << tileH*(frames/columns) << "\n255\n";
    motion.write(sheet.data(), sheet.size());
    if (!motion) return 3;
    std::cout << "Lanternfen renders deterministic gameplay and covers wide viewports without filtering.\n";
}
