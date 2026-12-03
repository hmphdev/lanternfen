#include "game.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace rainlight {
namespace {
constexpr double tickSeconds = 1.0 / 120;
constexpr double beaconX[] = {103, 240, 458};
constexpr double runSpeed = 64;
constexpr double wadeSpeed = 32;
constexpr double riseGravity = 500;
constexpr double fallGravity = 850;
constexpr double maxFall = 305;
constexpr double maxStep = 2;  // Small silhouette irregularities are walkable.

std::uint64_t hash(std::uint64_t x) {
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
    return x ^ (x >> 31);
}

double smooth(double t) { return t * t * (3 - 2 * t); }

double generatedFloor(double x) {
    // Adjacent chunks share their endpoint heights. Alternating shoals and
    // submerged beds guarantee wading as well as dry land in both directions.
    const double nodeX = x / worldChunk;
    const auto node = static_cast<std::int64_t>(std::floor(nodeX));
    const auto sample = [](std::int64_t i) {
        return (i % 2 == 0 ? 193.0 : 232.0) + hash(std::uint64_t(i) + 173) % 15;
    };
    const double a = sample(node), b = sample(node + 1);
    return a + (b - a) * smooth(nodeX - node);
}

std::size_t slot(std::int64_t chunk, int count) {
    const auto remainder = chunk % count;
    return static_cast<std::size_t>(remainder < 0 ? remainder + count : remainder);
}

double approach(double value, double target, double amount) {
    return value + std::clamp(target - value, -amount, amount);
}
} // namespace

Game::Game(LocomotionStyle style) : locomotion_(style) {
    ground_.fill(waterline);
    reset();
}

void Game::setTerrain(const std::uint8_t* foregroundPlate) {
    if (!foregroundPlate) return;

    for (int x = starterWest * scale; x <= starterEast * scale; ++x) {
        // Trace opaque ground connected to the bottom. This ignores hanging
        // foliage; rocks painted on the shoreline can be walked over.
        int y = height;
        while (y > 0 && foregroundPlate[(std::size_t(y - 1) * width + x) * 4 + 3] >= 192) {
            --y;
        }
        // The art has open water between the two banks. Extend a shallow
        // submerged bed across it so both shores can be reached on foot.
        ground_[x] = std::min(double(y) / scale, wadingBed);
    }
}

double Game::groundAt(double x) const {
    if (x < starterWest || x >= starterEast) {
        const bool west = x < starterWest;
        const double edge = west ? starterWest : starterEast;
        const double blend = smooth(std::min(1.0, std::abs(x - edge) / 96));
        const double a = starterEdgeHeight(west);
        return a + (generatedFloor(x) - a) * blend;
    }
    const double artX = x * scale;
    const int column = static_cast<int>(artX);
    const double rise = ground_[column + 1] - ground_[column];
    // Smooth rasterized slopes, but don't turn a vertical lip into a ramp.
    return ground_[column] + (std::abs(rise) <= maxStep ? rise * (artX - column) : 0);
}

std::int64_t Game::cameraPixel(SceneBounds bounds) const {
    const double span = bounds.right - bounds.left;
    // Narrow cover layouts follow more tightly; intentional pinch panning
    // can still move away from the player until movement resets the zoom.
    const double x = bounds.inspection ? cameraX_ * scale :
        std::clamp(cameraX_ * scale, player_.x * scale - bounds.right + span * .25,
                   player_.x * scale - bounds.left - span * .25);
    return static_cast<std::int64_t>(std::llround(x));
}

void Game::trackCamera() {
    // Anchor the opening composition when possible. A dead zone prevents
    // minor back-and-forth movements from dragging the whole scene.
    cameraX_ = std::clamp(cameraX_, player_.x - 300, player_.x - 120);
}

std::optional<Beacon> Game::waymark(std::int64_t chunk) {
    // Put the lights near the dry end of each chunk, with a seeded setback.
    const double setback = 9 + hash(std::uint64_t(chunk) + 431) % 17;
    const double x = double(chunk) * worldChunk + (chunk % 2 == 0 ? setback : worldChunk - setback);
    if (x > starterWest - 96 && x < starterEast + 96) return {};
    return Beacon{x, generatedFloor(x), false};
}

bool Game::waymarkLit(std::int64_t chunk) const {
    const auto& state = waymarks_[slot(chunk, waymarkSlots)];
    return state.lit && state.chunk == chunk;
}

std::int64_t Game::worldSnapshot() const {
    const auto chunk = static_cast<std::int64_t>(std::floor(player_.x / worldChunk));
    int flags = 0;
    for (std::size_t i = 0; i < beacons_.size(); ++i) {
        if (beacons_[i].lit) flags |= 1 << i;
    }
    if (won_) flags |= 1 << 3;
    if (waymark(chunk)) flags |= 1 << 4;
    if (waymarkLit(chunk)) flags |= 1 << 5;
    if (player_.x < starterWest || player_.x >= starterEast) flags |= 1 << 6;
    if (surfaceY() > waterline) flags |= 1 << 7;
    return chunk * 256 + flags;
}

void Game::reset(Origin origin) {
    player_ = {};
    // The exported box includes shadow below the visible boots. Calibrate its
    // anchor to the bank at spawn, then keep that offset across the scene.
    anchorOffset_ = player_.y - groundAt(player_.x);
    if (origin != Origin::bank) {
        player_.x = origin == Origin::west ? 85 : 430;
        player_.y = groundAt(player_.x) + anchorOffset_;
        player_.facing = origin == Origin::west ? 1 : -1;
    }
    for (std::size_t i = 0; i < beacons_.size(); ++i) {
        beacons_[i] = {beaconX[i], groundAt(beaconX[i]), false};
    }
    cameraX_ = 0;
    trackCamera();
    won_ = false;
    waymarks_.fill({});
    ticks_ = 0;
    remainder_ = jumpBuffer_ = coyote_ = 0;
    jumpEdge_ = false;
    locomotion_.reset();
}

void Game::step(const GameInput& input, double dt) {
    if (!std::isfinite(dt) || dt <= 0) return;
    const double move = std::isfinite(input.moveX) ? std::clamp(input.moveX, -1.0, 1.0) : 0;
    // Keep an input edge through render frames too short to run a physics tick.
    jumpEdge_ = jumpEdge_ || input.jumpPressed;
    remainder_ += std::min(dt, 1.0);  // Bound catch-up if the app has been suspended.
    while (remainder_ + 1e-10 >= tickSeconds) {
        remainder_ -= tickSeconds;
        tick(move, input.jumpHeld);
    }
    remainder_ = std::max(remainder_, 0.0);
}

void Game::tick(double move, bool jumpHeld) {
    PlayerState& p = player_;
    const double now = ++ticks_ * tickSeconds;
    const double oldX = p.x;
    if (jumpEdge_) jumpBuffer_ = .12;
    jumpEdge_ = false;
    if (p.grounded) coyote_ = .09;

    const double depth = std::max(0.0, p.y - anchorOffset_ - waterline);
    const double wet = std::clamp(depth / (wadingBed - waterline), 0.0, 1.0);
    const double speed = runSpeed + (wadeSpeed - runSpeed) * wet;
    // A deliberate launch, a planted stop, and less steering once airborne.
    const double accel = !p.grounded ? (move == 0 ? 35 : 135)
        : move == 0 ? 560 : p.vx * move < 0 ? 470 : 295 - 125 * wet;
    p.vx = approach(p.vx, move * speed, accel * tickSeconds);
    // Keep the silhouette facing the direction of travel while braking.
    if (std::abs(p.vx) > 2) p.facing = p.vx > 0 ? 1 : -1;

    if (jumpBuffer_ > 0 && coyote_ > 0) {
        p.grounded = false;
        p.vy = -185 + 45 * wet;
        jumpBuffer_ = coyote_ = 0;
    }
    if (!jumpHeld) p.vy = std::max(p.vy, -86.0);  // Tap for a shorter hop.
    jumpBuffer_ = std::max(0.0, jumpBuffer_ - tickSeconds);
    coyote_ = std::max(0.0, coyote_ - tickSeconds);

    const double oldFloor = groundAt(p.x) + anchorOffset_;
    const double nextX = p.x + p.vx * tickSeconds;
    const double nextFloor = groundAt(nextX) + anchorOffset_;
    double floor = oldFloor;
    if (p.y <= nextFloor + maxStep) {
        p.x = nextX;
        floor = nextFloor;
    } else {
        p.vx = 0;  // Too high to step into; jump above the lip first.
    }

    if (p.grounded && floor <= oldFloor + maxStep) {
        p.y = floor;
    } else {
        p.grounded = false;
        const double gravity = p.vy < 0 && jumpHeld ? riseGravity : fallGravity;
        p.vy = std::min(p.vy + gravity * tickSeconds, maxFall);
        p.y += p.vy * tickSeconds;
        if (p.y >= floor) {
            p.y = floor;
            if (p.vy >= 0) {
                p.landImpact = std::clamp((p.vy - 45) / 175, 0.0, 1.0);
                p.vy = 0;
                p.grounded = true;
                p.lastLand = now;
            }
        }
    }

    locomotion_.update(now, std::abs(p.x - oldX), p.vx, p.vy, move,
                       p.grounded, p.lastLand, p.landImpact);
    trackCamera();
    p.pose = locomotion_.pose();
    p.lastStep = locomotion_.lastStep();
    const auto reaches = [&](const Beacon& beacon) {
        const double dx = p.x - beacon.x;
        const double dy = p.y - anchorOffset_ - beacon.y;
        return dx * dx + dy * dy <= 12 * 12;
    };
    if (!won_) {
        for (Beacon& beacon : beacons_) if (reaches(beacon)) beacon.lit = true;
        won_ = std::all_of(beacons_.begin(), beacons_.end(), [](const Beacon& b) { return b.lit; });
    }
    if (p.x < starterWest - 84 || p.x > starterEast + 84) {
        const auto chunk = chunkAtPixel(static_cast<std::int64_t>(std::floor(p.x * scale)));
        // A marker can be close enough to light from the neighboring chunk.
        for (auto i = chunk - 1; i <= chunk + 1; ++i) {
            if (const auto marker = waymark(i); marker && reaches(*marker))
                waymarks_[slot(i, waymarkSlots)] = {i, true};
        }
    }
}

} // namespace rainlight
