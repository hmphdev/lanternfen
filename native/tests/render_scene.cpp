#include "rainlight.hpp"
#include "game.hpp"
#include "player_art.hpp"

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
    constexpr int stride = width + 13;
    auto initial = std::vector<std::uint8_t>(stride * height * 4, 0xcc);
    auto later = initial;
    {
        // Weight transfer must change the upper sprite, not shift the grounded sole.
        const auto bytes = spriteWidth * spriteHeight * 4;
        const auto* base = art.data() + 2*width*height*4 + 2*bytes;
        std::vector<std::uint8_t> contact(bytes), loaded(bytes);
        const auto a = paintVeyrPose(contact.data(), base, MotionPose::walk0);
        const auto b = paintVeyrPose(loaded.data(), base, MotionPose::walk1);
        assert(std::memcmp(contact.data(), loaded.data(), 20*scale*spriteWidth*4) != 0);
        assert(a.x != b.x && a.y != b.y);
        for (const auto* image : {&contact, &loaded}) {
            int bottom = -1;
            for (int y = 0; y < spriteHeight; ++y)
                for (int x = 0; x < 45*scale; ++x)
                    if ((*image)[(y*spriteWidth+x)*4+3] != 0) bottom = y;
            assert(bottom == 52*scale-1);
        }
    }
    {
        // A character without a lantern uses its own pixels, including when a
        // motion key is missing or the character is flipped to face left.
        CharacterAtlas character;
        const auto marker = [](int red) {
            CharacterFrame frame;
            frame.pixels.resize(spriteWidth * spriteHeight * 4);
            auto* pixel = frame.pixels.data() + (5*spriteWidth + 8)*4;
            pixel[0] = red;
            pixel[1] = 10;
            pixel[2] = 220;
            pixel[3] = 255;
            return frame;
        };
        character.idle = marker(230);
        character.poses[static_cast<std::size_t>(MotionPose::start)] = marker(190);
        Scene custom(art, &character);
        const auto checkMarker = [&](const Game& g, int red, int offset) {
            assert(custom.renderGame(later.data(), stride, 1.0, g, true));
            const auto& p = g.player();
            const int x = int(std::round((p.x-33)*scale - g.cameraPixel())) + offset;
            const int y = int(std::round((p.y-59)*scale)) + 5;
            const auto* pixel = later.data() + (y*stride+x)*4;
            assert(pixel[0] == red && pixel[1] == 10 && pixel[2] == 220 && pixel[3] == 255);
        };
        auto other = game;
        checkMarker(other, 230, 8);
        other.step({1}, 1.0/60);
        assert(other.player().pose == MotionPose::start);
        checkMarker(other, 190, 8);
        other.step({1}, .16);
        assert(other.player().pose <= MotionPose::walk7);
        checkMarker(other, 230, 8);
        other.reset(Origin::east);
        checkMarker(other, 230, spriteWidth-1-8);
    }
    Scene scene(std::move(art));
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
    constexpr int tileW = 216, tileH = 198, columns = 4, frames = 16;
    std::vector<char> sheet(tileW*tileH*frames*3);
    game.reset();
    now = 0;
    const auto capture = [&](int frame) {
        assert(scene.renderGame(later.data(), stride, now, game, true));
        const auto& p = game.player();
        const int left = std::clamp(int(std::round(p.x*scale - game.cameraPixel())) - tileW/2, 0, width-tileW);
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
        if (game.player().pose == static_cast<MotionPose>(captured))
            capture(captured++);
    }
    assert(captured == 8);
    step({1,true,true}, 1);
    assert(game.player().pose == MotionPose::takeoff);
    capture(8);
    step({1,true}, 8);
    assert(game.player().pose == MotionPose::tuck);
    capture(9);
    for (int i=0; i<25 && game.player().pose == MotionPose::tuck; ++i) step({1,true}, 1);
    assert(game.player().pose == MotionPose::reach);
    capture(10);
    for (int i=0; i<30 && !game.player().grounded; ++i) step({1,true}, 1);
    assert(game.player().pose == MotionPose::landHard);
    capture(11);
    step({1}, 5);
    assert(game.player().pose == MotionPose::recover);
    capture(12);
    step({1}, 6);
    step({}, 1);
    assert(game.player().pose == MotionPose::brakeNear || game.player().pose == MotionPose::brakeFar);
    capture(13);
    step({}, 16);
    assert(game.player().pose == MotionPose::idle);
    capture(14);
    step({-1}, 2);
    assert(game.player().pose == MotionPose::start && game.player().facing < 0);
    capture(15);
    std::ofstream motion(std::string(argv[2])+".motion.ppm", std::ios::binary);
    motion << "P6\n" << tileW*columns << ' ' << tileH*(frames/columns) << "\n255\n";
    motion.write(sheet.data(), sheet.size());
    if (!motion) return 3;
    // Render both extensions and the starter seams. Bounded composition must
    // leave unsampled pixels alone and match the full scene where the camera
    // is shared. Rerender after evicting strips to catch stale cache slots.
    const auto checkWorld = [&](const Game& explorer) {
        constexpr SceneBounds clipped{177, 154, width-127, height-2, true};
        std::fill(initial.begin(), initial.end(), 0xcc);
        assert(scene.renderGame(initial.data(), stride, 2.0, explorer, true, clipped));
        assert(scene.renderGame(later.data(), stride, 2.0, explorer, true));
        for (int y = 0; y < height; ++y) {
            const auto* row = initial.data() + y * stride * 4;
            for (int x = 0; x < stride; ++x) {
                if (y >= clipped.top && y < clipped.bottom && x >= clipped.left && x < clipped.right) {
                    assert(row[x*4+3] == 255);
                    assert(std::memcmp(row+x*4, later.data()+(y*stride+x)*4, 4) == 0);
                } else {
                    assert(std::all_of(row+x*4, row+x*4+4, [](auto b) { return b == 0xcc; }));
                }
            }
        }
    };
    for (double direction : {-1., 1.}) {
        game.reset(direction < 0 ? Origin::west : Origin::east);
        checkWorld(game);
        for (int i = 0; i < 30; ++i) game.step({direction}, 1);
        const auto explorer = game;
        checkWorld(explorer);
        const auto firstRender = later;
        for (int i = 0; i < 90; ++i) {
            game.step({-direction}, 1);
            if (i%3 == 0) assert(scene.renderGame(later.data(), stride, i, game, true));
        }
        checkWorld(explorer);
        assert(later == firstRender);
    }
    assert(viewport.resize(720, 1080));
    const auto crop = viewport.sourceBounds();
    const auto camera = game.cameraPixel(crop);
    assert(game.player().x * scale - camera >= crop.left && game.player().x * scale - camera < crop.right);
    assert(scene.renderGame(later.data(), stride, 2.0, game, false, crop));

    std::cout << "Lanternfen renders deterministic bidirectional terrain and covers wide viewports without filtering.\n";
}
