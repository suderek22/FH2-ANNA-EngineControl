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
};

inline AdaptiveDemand adaptive_demand(float set_speed, float speed, float distance, LeadVehicle lead) {
    const auto error = lead.gap - distance;
    // Use a comfortable stopping envelope for long approaches and a
    // proportional speed correction when close to the desired gap.
    const auto room = std::max(0.0f, error);
    const auto approach = std::sqrt(lead.speed * lead.speed + 3.0f * room);
    const auto target = std::min({set_speed, approach, std::max(0.0f, lead.speed + error * 0.30f)});
    if (target < 0.15f && speed < 0.75f) return {0.0f, 0.35f};
    const auto overspeed = speed - target;
    const auto speed_brake = std::clamp((overspeed - 0.5f) * 0.13f, 0.0f, 1.0f);
    const auto closing = std::max(0.0f, speed - lead.speed);
    // A close cut-in needs more braking than the speed controller requests.
    // Estimate the deceleration needed to arrest the closing speed before contact.
    const auto clearance = std::max(0.5f, lead.gap - 3.0f);
    const auto closing_brake = closing < 1.0f ? 0.0f : std::clamp(closing * closing / (2.0f * clearance * 6.0f), 0.0f, 1.0f);
    return {target, std::max(speed_brake, closing_brake)};
}

} // namespace engine_control
