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
        if (!target_) reset_demand();
        target_ = resume ? saved_ : std::optional<float>{speed};
        return true;
    }

    bool cancel() {
        if (!target_) return false;
        saved_ = target_;
        target_.reset();
        reset_demand();
        return true;
    }

    void adjust(float delta) {
        if (target_) target_ = std::clamp(*target_ + delta, minimum_speed, maximum_speed);
    }

    float throttle(float speed, float dt, std::optional<float> ceiling = {}) {
        if (!target_) return 0.0f;
        if (dt <= 0.0f) return demand_;

        // Use the measured acceleration to ease off before reaching the target.
        constexpr float acceleration_filter_seconds = 0.35f;
        if (previous_speed_) {
            const auto measured = (speed - *previous_speed_) / dt;
            acceleration_ += (measured - acceleration_) * dt / (acceleration_filter_seconds + dt);
        }
        previous_speed_ = speed;

        constexpr float maximum_throttle = 0.7f;
        constexpr float proportional_gain = 0.22f;
        constexpr float integral_gain = 0.075f;
        constexpr float acceleration_gain = 0.14f;
        const auto error = std::min(*target_, ceiling.value_or(*target_)) - speed;
        const auto correction = proportional_gain * error - acceleration_gain * acceleration_;
        const auto requested = integral_ + correction;

        // Avoid accumulating demand the car cannot use while the output is capped
        // or still ramping up. Keep the learned holding throttle near the target.
        constexpr float throttle_rise_per_second = 0.40f;
        constexpr float throttle_fall_per_second = 0.85f;
        const auto ramp_ceiling = demand_ + throttle_rise_per_second * dt;
        if ((error > 0.02f && requested < std::min(maximum_throttle, ramp_ceiling)) ||
            (error < -0.02f && requested > 0.0f)) {
            integral_ = std::clamp(integral_ + error * integral_gain * dt, 0.0f, maximum_throttle);
        }

        const auto desired = std::clamp(integral_ + correction, 0.0f, maximum_throttle);
        demand_ = std::clamp(desired, std::max(0.0f, demand_ - throttle_fall_per_second * dt), ramp_ceiling);
        return demand_;
    }

    void stop_throttle() { reset_demand(); }

    std::optional<float> target() const { return target_; }
    bool can_resume() const { return saved_.has_value(); }

private:
    void reset_demand() {
        demand_ = 0.0f;
        integral_ = 0.0f;
        acceleration_ = 0.0f;
        previous_speed_.reset();
    }

    std::optional<float> target_;
    std::optional<float> saved_;
    float demand_{};
    float integral_{};
    float acceleration_{};
    std::optional<float> previous_speed_;
};

} // namespace engine_control
