#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace rainlight {
inline constexpr int width = 480, height = 270;
inline constexpr int spriteWidth = 66, spriteHeight = 59;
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
