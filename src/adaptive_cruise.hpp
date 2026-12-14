#pragma once

#include <algorithm>
#include <cmath>
#include <optional>

namespace engine_control {

struct CruiseVector {
    float x, y, z;

    CruiseVector operator+(CruiseVector v) const { return {x + v.x, y + v.y, z + v.z}; }
    CruiseVector operator-(CruiseVector v) const { return {x - v.x, y - v.y, z - v.z}; }
    CruiseVector operator*(float s) const { return {x * s, y * s, z * s}; }
    float dot(CruiseVector v) const { return x * v.x + y * v.y + z * v.z; }
};

struct CruisePose {
    CruiseVector position;
    CruiseVector forward;
    float speed;
};

struct LeadVehicle {
    float gap;
    float speed;
};

inline std::optional<LeadVehicle> lead_in_path(const CruisePose& ego, const CruisePose& other, bool tracking = false) {
    if (ego.forward.dot(other.forward) < (tracking ? 0.68f : 0.75f)) return {};
    // The bisector follows the chord between two cars on a bend. Limit the
    // allowable heading change to avoid selecting vehicles across junctions.
    const auto chord = ego.forward + other.forward;
    const auto direction = chord * (1.0f / std::sqrt(chord.dot(chord)));
    const auto delta = other.position - ego.position;
    const auto ahead = delta.dot(direction);
    const auto lateral = delta - direction * ahead;
    // Give the current lead a little room before dropping it at the boundary.
    const auto corridor = tracking ? 1.9f : 1.5f;
    if (ahead <= 0.0f || ahead > 180.0f || lateral.dot(lateral) > corridor * corridor) return {};
    // Physics positions are vehicle centres. Use a nominal combined half-length
    // until the vehicle dimensions are available to the native sampler.
    return LeadVehicle{std::max(0.0f, ahead - 4.5f), other.speed};
}

struct AdaptiveDemand {
    float speed;
    float brake;
    bool urgent{};
};

inline float approach_gap(float selected, float speed, float lead_speed) {
    constexpr float full_gap_speed = 20.0f / 3.6f;
    constexpr float stopped_gap = 2.0f;
    const auto fraction = std::clamp(std::max(speed, lead_speed) / full_gap_speed, 0.0f, 1.0f);
    const auto blend = fraction * fraction * (3.0f - 2.0f * fraction);
    return stopped_gap + (selected - stopped_gap) * blend;
}

inline AdaptiveDemand adaptive_demand(float set_speed, float speed, float distance, LeadVehicle lead) {
    const auto error = lead.gap - approach_gap(distance, speed, lead.speed);
    const auto lead_speed = std::max(0.0f, lead.speed);
    const auto room = std::max(0.0f, error);

    // Regulate the approach in terms of closing speed. The absolute speed of
    // both cars should not make a small closing rate trigger an early brake.
    const auto closing_limit = std::min(room * 0.55f, std::sqrt(5.4f * room));
    const auto gap_speed = lead_speed + (error >= 0.0f ? closing_limit : error * 0.30f);
    const auto target = std::min(set_speed, std::max(0.0f, gap_speed));
    if (target < 0.15f && speed < 0.75f) return {0.0f, 0.35f};

    const auto overspeed = speed - target;
    const auto speed_brake = std::clamp((overspeed - 0.65f) * 0.065f, 0.0f, 0.55f);
    const auto closing = std::max(0.0f, speed - lead_speed);
    const auto clearance = std::max(0.5f, lead.gap - 3.0f);
    const auto needed = closing * closing / (2.0f * clearance);
    const bool urgent = closing > 1.0f && needed > 3.0f;
    const auto cut_in_brake = urgent ? std::min(1.0f, needed / 6.0f) : 0.0f;
    return {target, std::max(speed_brake, cut_in_brake), urgent};
}

inline float ramp_adaptive_brake(float previous, AdaptiveDemand demand, float dt) {
    constexpr float normal_rise = 0.45f;
    constexpr float urgent_rise = 5.0f;
    constexpr float release = 1.15f;
    const auto rise = demand.urgent ? urgent_rise : normal_rise;
    return std::clamp(demand.brake, std::max(0.0f, previous - release * dt), previous + rise * dt);
}

} // namespace engine_control
