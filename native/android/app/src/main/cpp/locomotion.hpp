#pragma once

#include <cmath>
#include <cstddef>

namespace rainlight {

// Semantic clips shared by the controller and all side-view character atlases.
// Walk keys are contact, weight down, passing, push-off, then the other foot.
enum class MotionPose : std::size_t {
    walk0, walk1, walk2, walk3, walk4, walk5, walk6, walk7,
    start, brakeNear, brakeFar, takeoff, tuck, reach, landSoft, landHard, recover,
    count, idle = count,
};
inline constexpr std::size_t motionPoseCount = static_cast<std::size_t>(MotionPose::count);
struct LocomotionStyle {
    static constexpr double defaultStepLength = 16;
    double stepLength = defaultStepLength; // Scene units between alternate foot contacts.
};

// Consumes resolved movement, not button events or character art. Intent only
// distinguishes active travel from braking. Poses never drive the collider.
class Locomotion {
public:
    explicit Locomotion(LocomotionStyle style)
        : stepLength_(std::isfinite(style.stepLength) && style.stepLength >= 1 && style.stepLength <= 128
                      ? style.stepLength : LocomotionStyle::defaultStepLength) {}

    void reset() { *this = Locomotion({stepLength_}); }

    void update(double now, double distance, double vx, double vy, double intent,
                bool grounded, double lastLand, double impact) {
        if (!grounded) {
            if (wasGrounded_) {
                airborneSince_ = now;
                launched_ = vy < -35;
            }
            wasGrounded_ = false;
            gait_ = 0;
            braking_ = moving_ = false;
            if (launched_ && vy < 0 && now - airborneSince_ < .05)
                pose_ = MotionPose::takeoff;
            else
                pose_ = launched_ && vy < 36 ? MotionPose::tuck : MotionPose::reach;
            return;
        }
        wasGrounded_ = true;
        const bool activelyMoving = distance > 0 && vx * intent > 0;
        if (activelyMoving) {
            if (!moving_) {
                gait_ = 0;
                startSince_ = now;
            }
            const double travel = gait_ + distance;
            if (travel >= stepLength_ && (gait_ < stepLength_ || travel >= 2 * stepLength_))
                lastStep_ = now;
            gait_ = std::fmod(travel, 2 * stepLength_);
            braking_ = false;
        } else if (moving_) {
            braking_ = true;
            brakeSince_ = now;
            brakePose_ = gait_ < stepLength_ ? MotionPose::brakeNear : MotionPose::brakeFar;
        }
        moving_ = activelyMoving;

        const double landAge = now - lastLand;
        const bool hard = impact >= .42;
        if (landAge < (hard ? .067 : .042))
            pose_ = hard ? MotionPose::landHard : MotionPose::landSoft;
        else if (landAge < (hard ? .117 : .075))
            pose_ = MotionPose::recover;
        else if (braking_ && now - brakeSince_ < .125)
            pose_ = now - brakeSince_ < .092 ? brakePose_ : MotionPose::recover;
        else if (activelyMoving)
            pose_ = gait_ < stepLength_ * .17 && now - startSince_ < .14
                ? MotionPose::start : static_cast<MotionPose>(walkFrame());
        else
            pose_ = MotionPose::idle;
    }

    MotionPose pose() const { return pose_; }
    double lastStep() const { return lastStep_; }

private:
    int walkFrame() const {
        const int frame = static_cast<int>(gait_ / stepLength_ * 4);
        return frame < 8 ? frame : 7;
    }

    double stepLength_;
    MotionPose pose_ = MotionPose::idle;
    MotionPose brakePose_ = MotionPose::brakeNear;
    double gait_ = 0;
    double startSince_ = 0;
    double lastStep_ = -1e9;
    double airborneSince_ = 0;
    double brakeSince_ = 0;
    bool wasGrounded_ = true;
    bool launched_ = false;
    bool moving_ = false;
    bool braking_ = false;
};

} // namespace rainlight
