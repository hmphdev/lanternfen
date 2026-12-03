#include "game.hpp"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <fstream>
#include <iostream>
#include <limits>
#include <vector>

using rainlight::Game;
using rainlight::GameInput;
using rainlight::MotionPose;
using rainlight::PlayerState;

namespace {
constexpr double tick = 1.0 / 120;

void advance(Game& game, GameInput input, int count) {
    for (int i = 0; i < count; ++i) {
        game.step(input, tick);
        input.jumpPressed = false;
    }
}

void checkReset(const Game& game) {
    const auto& p = game.player();
    assert(p.x == 149 && p.y == 216 && p.vx == 0 && p.vy == 0);
    assert(p.facing == 1 && p.pose == MotionPose::idle);
    assert(p.grounded && p.lastLand < 0 && p.lastStep < 0);
    assert(!game.won());
    for (const auto& b : game.beacons()) assert(!b.lit);
}

void checkSame(const PlayerState& a, const PlayerState& b) {
    assert(a.x == b.x && a.y == b.y && a.vx == b.vx && a.vy == b.vy);
    assert(a.facing == b.facing && a.grounded == b.grounded);
    assert(a.pose == b.pose);
    assert(a.lastLand == b.lastLand && a.lastStep == b.lastStep && a.landImpact == b.landImpact);
}
} // namespace

int main(int argc, char** argv) {
    using namespace rainlight;
    if (argc != 2) return 2;
    std::ifstream asset(argv[1], std::ios::binary);
    Game terrain;
    {
        std::vector<std::uint8_t> plate(width * height * 4);
        asset.seekg(plate.size()); // Skip the background plate.
        if (!asset.read(reinterpret_cast<char*>(plate.data()), plate.size())) return 2;
        terrain.setTerrain(plate.data());
        terrain.reset();
        for (const auto& b : terrain.beacons()) {
            const auto x = static_cast<int>(std::round(b.x * scale));
            const auto y = static_cast<int>(std::round(b.y * scale));
            assert(plate[(y * width + x) * 4 + 3] >= 192);
            assert(plate[((y - 1) * width + x) * 4 + 3] < 192);
        }
    } // Game must retain the derived data, not a pointer to the plate.

    auto game = terrain;
    checkReset(game);
    advance(game, {}, 240);
    checkReset(game);

    // A press survives a render frame that does not contain a physics tick.
    auto jumper = terrain;
    jumper.step({0, true, true}, tick / 4);
    assert(jumper.player().grounded);
    jumper.step({0, true, false}, 3 * tick / 4);
    assert(!jumper.player().grounded && jumper.player().vy < 0);
    assert(jumper.player().pose == MotionPose::takeoff);
    auto tap = terrain;
    advance(tap, {0, false, true}, 1);
    double fullApex = 216, tapApex = 216;
    int landings = 0, riseTicks = 0, fallTicks = 0;
    bool tucked = false, reached = false, caught = false, recovered = false;
    for (int i = 0; i < 150; ++i) {
        const double last = jumper.player().lastLand;
        advance(jumper, {0, true, false}, 1);
        advance(tap, {}, 1);
        if (!jumper.player().grounded) {
            if (jumper.player().vy < 0) ++riseTicks;
            else ++fallTicks;
        }
        fullApex = std::min(fullApex, jumper.player().y);
        tapApex = std::min(tapApex, tap.player().y);
        if (jumper.player().lastLand != last) ++landings;
        const auto pose = jumper.player().pose;
        tucked |= pose == MotionPose::tuck;
        reached |= pose == MotionPose::reach;
        caught |= pose == MotionPose::landSoft || pose == MotionPose::landHard;
        recovered |= pose == MotionPose::recover;
    }
    assert(fullApex < 190 && tapApex > fullApex + 15);
    assert(tucked && reached && caught && recovered && jumper.player().pose == MotionPose::idle);
    assert(landings == 1 && jumper.player().grounded && jumper.player().y == 216);
    assert(jumper.player().lastStep < 0 && jumper.player().lastLand > 0);
    assert(fallTicks < riseTicks && jumper.player().landImpact > tap.player().landImpact);
    assert(jumper.aboveGround() == 0);

    // Deliberate start and quick release without skating across the bank.
    auto braking = terrain;
    advance(braking, {1}, 8);
    assert(braking.player().vx > 0 && braking.player().vx < 24);
    assert(braking.player().pose == MotionPose::start);
    advance(braking, {1}, 24);
    const double releaseX = braking.player().x;
    advance(braking, {}, 1);
    assert(braking.player().pose == MotionPose::brakeNear || braking.player().pose == MotionPose::brakeFar);
    advance(braking, {}, 17);
    assert(braking.player().vx == 0 && braking.player().x - releaseX < 4);
    assert(braking.player().pose == MotionPose::idle);

    // Another character can have a shorter stride without changing movement.
    Game shortStride({8});
    Game normalStride;
    advance(shortStride, {1}, 29);
    advance(normalStride, {1}, 29);
    assert(shortStride.player().x == normalStride.player().x &&
           shortStride.player().vx == normalStride.player().vx);
    assert(shortStride.player().lastStep > 0 && normalStride.player().lastStep < 0);
    const auto shortPose = shortStride.player().pose;
    shortStride.reset();
    advance(shortStride, {1}, 29);
    assert(shortStride.player().pose == shortPose && shortStride.player().lastStep > 0);

    // The left beacon is on higher dry ground. The center and right beacons
    // can then be reached by walking the banks and wading the open channel.
    advance(game, {-1}, 132);
    assert(game.beacons()[0].lit && !game.beacons()[1].lit && !game.won());
    assert((game.worldSnapshot() & 15) == 1);
    assert(game.player().facing == -1 && game.player().grounded && game.player().y < 210);
    assert(game.player().lastStep > 0 && game.player().lastLand < 0);
    bool waded = false;
    for (int i = 0; i < 1400; ++i) {
        advance(game, {1}, 1);
        const auto& p = game.player();
        assert(p.grounded && (p.pose <= MotionPose::brakeFar ||
                              p.pose == MotionPose::recover || p.pose == MotionPose::idle));
        if (p.x > 355 && p.x < 375) {
            assert(p.y > 245 && p.y < sceneHeight && p.vx > 0 && p.vx < 50);
            waded = true;
        }
    }
    assert(waded && game.won() && game.player().x >= game.beacons().back().x);
    assert((game.worldSnapshot() & 15) == 15);
    assert(game.player().x > starterEast && game.player().vx > 0 && game.player().facing == 1);
    advance(game, {-1}, 1400);
    assert(game.won() && game.player().grounded && game.player().x < game.beacons().front().x);
    game.reset();
    checkReset(game);
    assert(game.beacons().back().y == terrain.beacons().back().y);

    // Every selectable origin begins on the terrain and can finish the route.
    for (const auto origin : {Origin::west, Origin::bank, Origin::east}) {
        auto trip = terrain;
        trip.reset(origin);
        const auto spawn = trip.player();
        const double expected = origin == Origin::west ? 85 : origin == Origin::east ? 430 : 149;
        assert(spawn.x == expected && spawn.grounded && !trip.won());
        advance(trip, {}, 1);
        assert(trip.player().y == spawn.y);
        for (int i = 0; i < 1600 && trip.player().x > 90; ++i) advance(trip, {-1}, 1);
        for (int i = 0; i < 1600 && !trip.won(); ++i) advance(trip, {1}, 1);
        assert(trip.won());
        trip.reset(origin);
        assert(trip.player().x == spawn.x && !trip.won());
    }

    // Cross many chunks in both directions without jumping. Check the stick
    // can be held through both seams, and generated water slows movement.
    for (double direction : {-1., 1.}) {
        auto explorer = terrain;
        explorer.reset(direction < 0 ? Origin::west : Origin::east);
        bool dry = false, wet = false, activated = false;
        for (int second = 0; second < 180; ++second) {
            const double previous = explorer.player().x;
            explorer.step({direction}, 1);
            const auto& p = explorer.player();
            assert(p.grounded && std::abs(explorer.aboveGround()) < 1e-9);
            assert((p.x - previous) * direction > 20);
            const double viewX = p.x - double(explorer.cameraPixel()) / scale;
            assert(viewX >= 119.8 && viewX <= 300.2);
            if (p.x < starterWest-96 || p.x > starterEast+96) {
                if (explorer.surfaceY() < waterline) dry |= std::abs(p.vx) > 58;
                if (explorer.surfaceY() > 232) wet |= std::abs(p.vx) < 46;
                const auto chunk = chunkAtPixel(std::int64_t(std::floor(p.x * scale)));
                const auto packed = explorer.worldSnapshot();
                const auto flags = static_cast<std::uint64_t>(packed) & 255;
                assert((packed - static_cast<std::int64_t>(flags)) / 256 == chunk);
                assert((flags & 64) != 0);
                assert(bool(flags & 128) == (explorer.surfaceY() > waterline));
                assert(bool(flags & 16) == Game::waymark(chunk).has_value());
                assert(bool(flags & 32) == explorer.waymarkLit(chunk));
                activated |= explorer.waymarkLit(chunk);
            }
        }
        assert((explorer.player().x - (direction < 0 ? starterWest : starterEast)) * direction > 8000);
        assert(dry && wet && activated);
        const auto first = direction < 0 ? -1 : 4;
        assert(!explorer.waymarkLit(first)); // Old activation state has been recycled.
        explorer.reset();
        checkReset(explorer);
    }
    assert(chunkAtPixel(-1) == -1 && chunkAtPixel(-worldChunk*scale-1) == -2);
    for (int i = -40; i <= 40; ++i) {
        const double x = i * worldChunk;
        const auto marker = Game::waymark(i);
        if (marker) assert(marker->y == terrain.groundAt(marker->x) && marker->y < waterline + 4);
        if (x < starterWest || x > starterEast)
            assert(std::abs(terrain.groundAt(x-.001) - terrain.groundAt(x+.001)) < .01);
    }
    for (int edge : {starterWest, starterEast})
        assert(std::abs(terrain.groundAt(edge-.001) - terrain.groundAt(edge+.001)) < .01);

    // Aligned input intervals produce the same state when batched by frames.
    auto batched = terrain;
    advance(game, {1, true, true}, 60);
    batched.step({1, true, true}, 60 * tick);
    advance(game, {-1}, 80);
    for (int i = 0; i < 20; ++i) batched.step({-1}, 4 * tick);
    checkSame(game.player(), batched.player());
    for (std::size_t i = 0; i < game.beacons().size(); ++i) {
        assert(game.beacons()[i].lit == batched.beacons()[i].lit);
    }
    game.step({1, true, true}, std::numeric_limits<double>::infinity());
    checkSame(game.player(), batched.player());

    // Artificial bank with a lip: walking can't enter it, jumping can land
    // on top, and walking off ledges falls to the lower floor.
    std::vector<std::uint8_t> lip(width * height * 4);
    for (int x = 0; x < width; ++x) {
        const int surface = x >= 160 * scale && x < 220 * scale ? 190 : 208;
        for (int y = surface * scale; y < height; ++y) lip[(y * width + x) * 4 + 3] = 255;
    }
    game.setTerrain(lip.data());
    game.reset();
    advance(game, {1}, 100);
    assert(game.player().x < 160 && game.player().grounded && game.player().y == 216);
    advance(game, {1, true, true}, 78);
    assert(game.player().x > 160 && game.player().x < 220);
    assert(game.player().grounded && game.player().y == 198 && game.player().lastLand > 0);
    const double firstLand = game.player().lastLand;
    advance(game, {1}, 120);
    assert(game.player().x > 220 && game.player().grounded && game.player().y == 216);
    assert(game.player().lastLand > firstLand);

    std::cout << "Gameplay verified: terrain, walking, jumping, wading, beacons, reset, and fixed-step replay.\n";
}
