#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace engine_control {

struct EmergencyLights {
    bool flashing{};
    bool hazards{};
};

class EmergencySignal {
public:
    EmergencyLights update(std::uint64_t now, float speed, float brake, bool enabled, bool auto_hazards) {
        if (!enabled) {
            *this = {};
            return {};
        }
        speed = std::abs(speed);
        if (!previous_tick || now - previous_tick > 250) {
            deceleration = 0.0f;
            hard_since = 0;
            event = false;
        } else if (now > previous_tick) {
            const float dt = static_cast<float>(now - previous_tick) * 0.001f;
            const auto measured = (previous_speed - speed) / dt;
            deceleration += (measured - deceleration) * dt / (0.12f + dt);
        }
        previous_tick = now;
        previous_speed = speed;

        if (speed >= 12.0f && brake >= 0.75f && deceleration >= 4.5f) {
            if (!hard_since) hard_since = now;
            if (now - hard_since >= 125) event = true;
        } else {
            hard_since = 0;
        }
        if (event && speed < 0.35f && brake > 0.15f) {
            hazards = auto_hazards;
            event = false;
        } else if (event && brake < 0.35f) {
            event = false;
        }
        if (speed > 1.0f || !auto_hazards) hazards = false;
        return {event && speed >= 0.35f, hazards};
    }

private:
    std::uint64_t previous_tick{};
    std::uint64_t hard_since{};
    float previous_speed{};
    float deceleration{};
    bool event{};
    bool hazards{};
};

inline float unassisted_steering(float current, float input, float dt) {
    if (std::abs(input) < 0.08f) return current;
    constexpr float unassisted_rate = 0.9f;
    const auto step = unassisted_rate * dt;
    return current + std::clamp(input - current, -step, step);
}

inline float launch_target(float idle, float redline) {
    if (!std::isfinite(idle) || !std::isfinite(redline) || idle < 350.0f || redline <= idle + 1000.0f)
        return 0.0f;
    return std::clamp(redline * 0.46f, idle + 500.0f, redline - 500.0f);
}

} // namespace engine_control
