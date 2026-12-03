#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace rainlight {
inline constexpr int scale = 2;
inline constexpr int sceneWidth = 480, sceneHeight = 270;
inline constexpr int width = sceneWidth * scale, height = sceneHeight * scale;
inline constexpr int spriteWidth = 66 * scale, spriteHeight = 59 * scale;
inline constexpr std::size_t assetSize = (2 * width * height + 5 * spriteWidth * spriteHeight) * 4;

class Scene {
public:
    explicit Scene(std::vector<std::uint8_t> art);
    // RGBA8888, four bytes per pixel. Stride is in pixels.
    bool render(std::uint8_t* output, int stride, double seconds) const;

private:
    std::vector<std::uint8_t> art_;
};
}
