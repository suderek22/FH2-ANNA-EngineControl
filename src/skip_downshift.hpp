#pragma once

#include <algorithm>
#include <cmath>

#include "policy.hpp"

namespace engine_control {

struct ShiftGear {
    float ratio;
    ShiftPoints thresholds;
};

inline bool valid_shift_gear(const ShiftGear& gear) {
    return std::isfinite(gear.ratio) && gear.ratio > 0.0f &&
           std::isfinite(gear.thresholds.upshift) && std::isfinite(gear.thresholds.downshift) &&
           gear.thresholds.downshift >= 0.0f && gear.thresholds.upshift > gear.thresholds.downshift;
}

template<class ReadGear>
unsigned skip_downshift(unsigned requested, float shaft_speed, float redline, float scale, ReadGear read) {
    if (requested <= 1 || requested >= 9 || !std::isfinite(shaft_speed) ||
        shaft_speed <= 0.0f || !std::isfinite(redline) || redline <= 0.0f) return requested;
    auto target = requested;
    auto current = read(target);
    while (target > 1 && valid_shift_gear(current) && shaft_speed * current.ratio < current.thresholds.downshift * scale) {
        const auto lower = read(target - 1);
        if (!valid_shift_gear(lower) || lower.ratio <= current.ratio ||
            shaft_speed * lower.ratio >= std::min(redline, lower.thresholds.upshift * scale)) break;
        --target;
        current = lower;
    }
    return target;
}

template<class ReadGear>
unsigned skip_upshift(unsigned requested, unsigned gear_count, float shaft_speed,
                      float redline, float scale, ReadGear read) {
    const auto limit = std::min(gear_count, 9u);
    if (requested < 2 || requested >= limit || !std::isfinite(shaft_speed) ||
        shaft_speed <= 0.0f || !std::isfinite(redline) || redline <= 0.0f) return requested;
    auto target = requested;
    auto current = read(target);
    while (target + 1 < limit && valid_shift_gear(current) &&
           shaft_speed * current.ratio > current.thresholds.upshift * scale) {
        const auto higher = read(target + 1);
        const auto rpm = shaft_speed * higher.ratio;
        if (!valid_shift_gear(higher) || higher.ratio >= current.ratio ||
            rpm >= redline || rpm < higher.thresholds.downshift * scale) break;
        ++target;
        current = higher;
    }
    return target;
}

} // namespace engine_control
