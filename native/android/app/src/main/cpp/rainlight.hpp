#pragma once

#include <cstddef>
#include <cstdint>
#include <array>
#include <vector>

namespace rainlight {
class Game;
inline constexpr int scale = 3;
inline constexpr int sceneWidth = 480, sceneHeight = 270;
inline constexpr int width = sceneWidth * scale, height = sceneHeight * scale;
inline constexpr int spriteWidth = 66 * scale, spriteHeight = 59 * scale;
inline constexpr std::size_t assetSize = (2 * width * height + 5 * spriteWidth * spriteHeight) * 4;

// Maps the composed scene to an edge-to-edge physical viewport with nearest sampling.
class CoverViewport {
public:
    bool resize(int viewportWidth, int viewportHeight, double magnification = 1,
                double centerX = .5, double centerY = .5, double verticalAnchor = .64);
    bool blit(const std::uint8_t* source, int sourceStride,
              std::uint8_t* output, int outputStride) const;

private:
    struct ColumnRun { int source, count; };
    std::vector<ColumnRun> runs_;
    std::vector<int> rows_;
    int outputWidth_ = 0;
    bool contiguous_ = false;
};

class Scene {
public:
    explicit Scene(std::vector<std::uint8_t> art);
    // RGBA8888, four bytes per pixel. Stride is in pixels.
    bool render(std::uint8_t* output, int stride, double seconds) const;
    bool renderGame(std::uint8_t* output, int stride, double seconds,
                    const Game& game, bool reducedMotion) const;

private:
    bool compose(std::uint8_t* output, int stride, double seconds,
                 const Game* game, bool reducedMotion) const;
    struct Sprite {
        std::vector<std::uint8_t> pixels;
        std::vector<std::uint32_t> plan;
    };
    // (offset, length) pairs; length > 0 => memcpy of that many pixels,
    // length == 0 => blend one semi-transparent pixel at that offset.
    std::vector<std::uint32_t> buildLayerPlan(const std::uint8_t* src,
                                              std::uint32_t w, std::uint32_t h) const;
    std::vector<std::uint8_t> art_;
    std::vector<std::uint32_t> platePlan_;
    std::array<std::vector<std::uint32_t>, 5> spritePlans_;
    std::array<std::array<Sprite, 15>, 2> playerArt_;
    std::vector<double> lanternFalloff_;
};
}
