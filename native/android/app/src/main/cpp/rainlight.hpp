#pragma once

#include "locomotion.hpp"

#include <cstddef>
#include <cstdint>
#include <array>
#include <optional>
#include <vector>

namespace rainlight {
class Game;
inline constexpr int scale = 3;
inline constexpr int sceneWidth = 480, sceneHeight = 270;
inline constexpr int width = sceneWidth * scale, height = sceneHeight * scale;
inline constexpr int spriteWidth = 66 * scale, spriteHeight = 59 * scale;
inline constexpr std::size_t assetSize = (2 * width * height + 5 * spriteWidth * spriteHeight) * 4;

struct SpriteAnchor { int x, y; }; // Art pixels from top left, before flipping.
struct CharacterFrame {
    std::vector<std::uint8_t> pixels; // Transparent spriteWidth x spriteHeight RGBA.
    std::optional<SpriteAnchor> light; // None for characters without a light.
};
struct CharacterAtlas {
    CharacterFrame idle;
    std::array<CharacterFrame, motionPoseCount> poses;
};

struct SceneBounds {
    int left = 0, top = 0, right = width, bottom = height;
    bool inspection = false;
};

// Maps the composed scene to an edge-to-edge physical viewport with nearest sampling.
class CoverViewport {
public:
    bool resize(int viewportWidth, int viewportHeight, double magnification = 1,
                double centerX = .5, double centerY = .5, double verticalAnchor = .64);
    bool blit(const std::uint8_t* source, int sourceStride,
              std::uint8_t* output, int outputStride) const;
    SceneBounds sourceBounds() const;

private:
    struct ColumnRun { int source, count; };
    std::vector<ColumnRun> runs_;
    std::vector<int> rows_;
    int outputWidth_ = 0;
    bool contiguous_ = false;
    bool inspection_ = false;
};

class Scene {
public:
    // Omit the atlas for Veyr. A supplied atlas must have a valid idle frame;
    // missing/invalid motion frames fall back to that character's idle.
    explicit Scene(std::vector<std::uint8_t> art, const CharacterAtlas* character = nullptr);
    // RGBA8888, four bytes per pixel. Stride is in pixels.
    bool render(std::uint8_t* output, int stride, double seconds) const;
    bool renderGame(std::uint8_t* output, int stride, double seconds,
                    const Game& game, bool reducedMotion, SceneBounds bounds = {}) const;

private:
    bool compose(std::uint8_t* output, int stride, double seconds,
                 const Game* game, bool reducedMotion, SceneBounds bounds) const;
    void drawTerrain(std::uint8_t* output, int stride, const Game& game,
                     std::int64_t camera, SceneBounds bounds) const;
    struct TerrainStrip {
        std::int64_t chunk = 0;
        int start = 0, end = 0;
        double edgeHeight = 0;
        std::vector<std::uint8_t> pixels;
    };
    const TerrainStrip& terrainStrip(const Game& game, std::int64_t chunk, int start, int end) const;
    // A direct-mapped cache, large enough for the entire 480-unit source
    // window plus adjacent strips. Only generated columns are allocated.
    mutable std::array<TerrainStrip, 6> terrainCache_;
    std::array<std::array<std::uint8_t, height * 4>, 2> starterEdges_{};
    struct Sprite {
        std::vector<std::uint8_t> pixels;
        std::vector<std::uint32_t> plan;
        std::optional<SpriteAnchor> light;
    };
    void storeFrame(std::size_t frame, const std::uint8_t* pixels, std::optional<SpriteAnchor> light);
    // (offset, length) pairs; length > 0 => memcpy of that many pixels,
    // length == 0 => blend one semi-transparent pixel at that offset.
    std::vector<std::uint32_t> buildLayerPlan(const std::uint8_t* src,
                                              std::uint32_t w, std::uint32_t h) const;
    std::vector<std::uint8_t> art_;
    std::vector<std::uint32_t> platePlan_;
    std::array<std::size_t, height + 1> plateRows_{};
    static constexpr std::size_t idleFrameCount = 5;
    std::array<std::array<Sprite, idleFrameCount + motionPoseCount>, 2> playerArt_;
    bool animatedIdle_ = true;
    std::vector<double> lanternFalloff_;
};
}
