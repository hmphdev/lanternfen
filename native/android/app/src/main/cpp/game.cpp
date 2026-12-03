#include "game.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace rainlight {
namespace {
constexpr double tickSeconds = 1.0 / 120;
constexpr double waterline = 209;
constexpr double wadingBed = sceneHeight - 24;
constexpr int leftEdge = 78;  // The alder hides the bank farther left.
constexpr int rightEdge = sceneWidth - 14;
constexpr double beaconX[] = {103, 240, 458};
constexpr double runSpeed = 64;
constexpr double wadeSpeed = 32;
constexpr double riseGravity = 500;
constexpr double fallGravity = 850;
constexpr double maxFall = 305;
constexpr double maxStep = 2;  // Small silhouette irregularities are walkable.
constexpr double pi = 3.14159265358979323846;

double approach(double value, double target, double amount) {
    return value + std::clamp(target - value, -amount, amount);
}
} // namespace

Game::Game() {
    ground_.fill(waterline);
    reset();
}

void Game::setTerrain(const std::uint8_t* foregroundPlate) {
    if (!foregroundPlate) return;

    for (int x = leftEdge * scale; x < width; ++x) {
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
    const double artX = std::clamp(x, double(leftEdge), double(rightEdge)) * scale;
    const int column = static_cast<int>(artX);
    const double rise = ground_[column + 1] - ground_[column];
    // Smooth rasterized slopes, but don't turn a vertical lip into a ramp.
    return ground_[column] + (std::abs(rise) <= maxStep ? rise * (artX - column) : 0);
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
    won_ = false;
    ticks_ = 0;
    remainder_ = jumpBuffer_ = coyote_ = gait_ = 0;
    jumpEdge_ = false;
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
    const double nextX = std::clamp(p.x + p.vx * tickSeconds, double(leftEdge), double(rightEdge));
    const double nextFloor = groundAt(nextX) + anchorOffset_;
    double floor = oldFloor;
    if (p.y <= nextFloor + maxStep) {
        if (nextX == leftEdge || nextX == rightEdge) p.vx = 0;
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

    updateAnimation(std::abs(p.x - oldX));
    for (Beacon& beacon : beacons_) {
        const double dx = p.x - beacon.x;
        const double dy = p.y - anchorOffset_ - beacon.y;
        if (dx * dx + dy * dy <= 12 * 12) beacon.lit = true;
    }
    won_ = std::all_of(beacons_.begin(), beacons_.end(), [](const Beacon& b) { return b.lit; });
}

void Game::updateAnimation(double distance) {
    PlayerState& p = player_;
    if (!p.grounded) {
        gait_ = 0;
        p.walkFrame = 0;
        p.bob = 0;
        return;
    }

    constexpr double stride = 13;  // Match the planted boot's travel across a half-cycle.
    if (distance == 0) gait_ = 0;
    const double nextGait = gait_ + distance;
    if (std::floor(nextGait / stride) > std::floor(gait_ / stride)) {
        p.lastStep = ticks_ * tickSeconds;
    }
    gait_ = std::fmod(nextGait, 2 * stride);
    const double swing = std::sin(gait_ * pi / stride);
    const double effort = std::min(distance / (runSpeed * tickSeconds), 1.0);
    p.walkFrame = std::min(7, int(gait_ / (2 * stride) * 8));
    // A slight weight transfer; large vertical offsets pull the planted boot
    // visibly off the bank and make the lantern bounce with every step.
    p.bob = -.45 * std::abs(swing) * effort;
}

} // namespace rainlight
