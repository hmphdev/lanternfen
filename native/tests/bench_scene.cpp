#include "rainlight.hpp"
#include "game.hpp"

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <vector>

namespace {
using Clock = std::chrono::steady_clock;

struct Sample {
    const char* name;
    double totalMs = 0;
    std::uint64_t count = 0;
    void add(const char* n, double ms) {
        name = n;
        totalMs += ms;
        ++count;
    }
    void report() const {
        std::printf("%-16s %7.3f ms/frame (%llu frames)\n",
                    name, totalMs / count, static_cast<unsigned long long>(count));
    }
};

std::vector<std::uint8_t> loadAsset(const char* path) {
    std::ifstream asset(path, std::ios::binary);
    if (!asset) { std::fprintf(stderr, "cannot open %s\n", path); std::exit(2); }
    return std::vector<std::uint8_t>((std::istreambuf_iterator<char>(asset)), {});
}
}

int main(int argc, char** argv) {
    if (argc != 2) { std::fprintf(stderr, "usage: bench_scene <asset>\n"); return 2; }
    using namespace rainlight;
    const auto art = loadAsset(argv[1]);
    if (art.size() != assetSize) return 2;
    Scene scene(art);
    Game game;
    game.setTerrain(art.data() + width*height*4);
    game.reset();

    const int sceneStride = width + 13;
    std::vector<std::uint8_t> frameOut(sceneStride * height * 4);

    constexpr int wide = 2400, tall = 1080, wideStride = wide + 9;
    CoverViewport viewport;
    if (!viewport.resize(wide, tall)) { std::fprintf(stderr, "resize failed\n"); return 2; }
    std::vector<std::uint8_t> screenOut(wideStride * tall * 4);

    // Warm-up: pages, caches, branch predictors.
    for (int i = 0; i < 30; ++i) scene.render(frameOut.data(), sceneStride, i * 0.037);
    for (int i = 0; i < 30; ++i) viewport.blit(frameOut.data(), sceneStride, screenOut.data(), wideStride);

    constexpr int frames = 600;
    Sample compose, blit, total;
    for (int i = 0; i < frames; ++i) {
        const double t = i * 0.033;
        const auto start = Clock::now();
        if (!scene.render(frameOut.data(), sceneStride, t)) return 2;
        const auto mid = Clock::now();
        if (!viewport.blit(frameOut.data(), sceneStride, screenOut.data(), wideStride)) return 2;
        const auto end = Clock::now();
        compose.add("compose", std::chrono::duration<double, std::milli>(mid - start).count());
        blit.add("cover blit", std::chrono::duration<double, std::milli>(end - mid).count());
        total.add("frame total", std::chrono::duration<double, std::milli>(end - start).count());
    }
    compose.report();
    blit.report();
    total.report();

    constexpr int cappedWidth = 1789, cappedHeight = 805;
    if (!viewport.resize(cappedWidth, cappedHeight, 1, .5, .5, .86)) return 2;
    Sample gameplay;
    for (int i = 0; i < frames; ++i) {
        const bool right = i < frames/2;
        const auto start = Clock::now();
        game.step({right ? 1.0 : -1.0, i%90 < 18, i%90 == 0}, 1.0/60);
        if (!scene.renderGame(frameOut.data(), sceneStride, i/60.0, game, false, viewport.sourceBounds()) ||
            !viewport.blit(frameOut.data(), sceneStride, screenOut.data(), wideStride)) return 2;
        gameplay.add("playable frame", std::chrono::duration<double, std::milli>(Clock::now() - start).count());
    }
    gameplay.report();
    for (double direction : {-1., 1.}) {
        game.reset(direction < 0 ? Origin::west : Origin::east);
        for (int i = 0; i < 15; ++i) game.step({direction}, 1);
        Sample streamed;
        for (int i = 0; i < frames; ++i) {
            const auto start = Clock::now();
            game.step({direction}, 1.0/60);
            if (!scene.renderGame(frameOut.data(), sceneStride, i/60.0, game, false, viewport.sourceBounds()) ||
                !viewport.blit(frameOut.data(), sceneStride, screenOut.data(), wideStride)) return 2;
            streamed.add(direction < 0 ? "streaming west" : "streaming east",
                         std::chrono::duration<double, std::milli>(Clock::now() - start).count());
        }
        streamed.report();
    }
    return 0;
}
