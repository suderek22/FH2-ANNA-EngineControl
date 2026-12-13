#pragma once

#include <algorithm>
#include <cmath>
#include <optional>

namespace engine_control {

class CruiseControl {
public:
    static constexpr float minimum_speed = 5.0f;
    static constexpr float maximum_speed = 110.0f;

    bool engage(float speed, bool resume) {
        if (!std::isfinite(speed) || speed < minimum_speed || speed > maximum_speed || (resume && !saved_)) return false;
        target_ = resume ? saved_ : std::optional<float>{speed};
        demand_ = 0.0f;
        integral_ = 0.0f;
        return true;
    }

    bool cancel() {
        if (!target_) return false;
        saved_ = target_;
        target_.reset();
        demand_ = 0.0f;
        integral_ = 0.0f;
        return true;
    }

    void adjust(float delta) {
        if (target_) target_ = std::clamp(*target_ + delta, minimum_speed, maximum_speed);
    }

    float throttle(float speed, float dt) {
        if (!target_) return 0.0f;
        const auto error = *target_ - speed;
        constexpr float maximum_throttle = 0.7f;
        integral_ = std::clamp(integral_ + error * 0.10f * dt, 0.0f, maximum_throttle);
        const auto desired = std::clamp(error * 0.30f + integral_, 0.0f, maximum_throttle);
        demand_ = error < -0.5f ? 0.0f : std::min(desired, demand_ + 0.45f * dt);
        return demand_;
    }

    std::optional<float> target() const { return target_; }
    bool can_resume() const { return saved_.has_value(); }

private:
    std::optional<float> target_;
    std::optional<float> saved_;
    float demand_{};
    float integral_{};
};

} // namespace engine_control
