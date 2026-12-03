#pragma once

#include "rainlight.hpp"

#include <array>
#include <cstdint>

namespace rainlight {

struct GameInput {
    double moveX = 0;  // Analog direction, -1 to +1.
    bool jumpHeld = false;
    bool jumpPressed = false;  // One edge, not a repeat while held.
};

struct PlayerState {
    // Bottom-center of the sprite box in scene units; draw at (x-33, y-59).
    double x = 149, y = 216;
    double vx = 0, vy = 0;  // Scene units per second, positive y down.
    double facing = 1;      // +1 = original art orientation; -1 = mirrored.
    MotionPose pose = MotionPose::idle; // Presentation only.
    bool grounded = true;
    double lastLand = -1e9, lastStep = -1e9;  // Simulation seconds since reset.
    double landImpact = 0;  // Normalized vertical speed at last contact.
};

struct Beacon {
    double x = 0, y = 0;  // Base of the beacon on the bank, in scene units.
    bool lit = false;
};

enum class Origin { west, bank, east };

inline constexpr int starterWest = 78, starterEast = sceneWidth - 14;
inline constexpr int worldChunk = 128;
inline constexpr double waterline = 209, wadingBed = sceneHeight - 24;

inline std::int64_t chunkAtPixel(std::int64_t x) {
    constexpr int pixels = worldChunk * scale;
    return x / pixels - (x % pixels < 0);
}

class Game {
public:
    explicit Game(LocomotionStyle style = {});
    // Takes the foreground RGBA8888 plate (width x height), not the full asset.
    // The pixels are only read during this call; follow it with reset().
    void setTerrain(const std::uint8_t* foregroundPlate);
    void reset(Origin origin = Origin::bank);
    // dt is in seconds (up to one second of catch-up per call). Physics and
    // event timestamps advance at 120 Hz.
    void step(const GameInput& input, double dt);

    const PlayerState& player() const { return player_; }
    double surfaceY() const { return groundAt(player_.x); }
    double aboveGround() const { return surfaceY() + anchorOffset_ - player_.y; }
    const std::array<Beacon, 3>& beacons() const { return beacons_; }
    bool won() const { return won_; }
    // Android wire snapshot: signed chunk above 8 bits of local facts.
    std::int64_t worldSnapshot() const;
    double groundAt(double x) const;
    std::int64_t cameraPixel(SceneBounds bounds = {}) const;
    double starterEdgeHeight(bool west) const { return ground_[(west ? starterWest : starterEast) * scale]; }

    // One deterministic optional waymark per generated chunk. The starter
    // objective is separate. Only nearby activation state is retained.
    static std::optional<Beacon> waymark(std::int64_t chunk);
    bool waymarkLit(std::int64_t chunk) const;

private:
    void trackCamera();
    void tick(double move, bool jumpHeld);

    std::array<double, width> ground_{};
    double cameraX_ = 0;
    double anchorOffset_ = 0;
    PlayerState player_;
    std::array<Beacon, 3> beacons_{};
    bool won_ = false;
    static constexpr int waymarkSlots = 9;
    struct WaymarkState { std::int64_t chunk = 0; bool lit = false; };
    std::array<WaymarkState, waymarkSlots> waymarks_{};

    std::uint64_t ticks_ = 0;
    double remainder_ = 0;
    bool jumpEdge_ = false;
    double jumpBuffer_ = 0;
    double coyote_ = 0;
    Locomotion locomotion_;
};

} // namespace rainlight
