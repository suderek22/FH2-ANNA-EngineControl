#pragma once

#include <algorithm>
#include <cmath>

#include "policy.hpp"

namespace engine_control {

struct ShiftGear {
    float ratio;
    ShiftPoints thresholds;
};

template<class ReadGear>
unsigned skip_downshift(unsigned requested, float shaft_speed, float redline, float scale, ReadGear read) {
    if (requested <= 1 || requested >= 9 || !std::isfinite(shaft_speed) ||
        shaft_speed <= 0.0f || !std::isfinite(redline) || redline <= 0.0f) return requested;
    const auto valid = [](const ShiftGear& gear) {
        return std::isfinite(gear.ratio) && gear.ratio > 0.0f &&
               std::isfinite(gear.thresholds.upshift) && std::isfinite(gear.thresholds.downshift) &&
               gear.thresholds.downshift >= 0.0f && gear.thresholds.upshift > gear.thresholds.downshift;
    };
    auto target = requested;
    auto current = read(target);
    while (target > 1 && valid(current) && shaft_speed * current.ratio < current.thresholds.downshift * scale) {
        const auto lower = read(target - 1);
        if (!valid(lower) || lower.ratio <= current.ratio ||
            shaft_speed * lower.ratio >= std::min(redline, lower.thresholds.upshift * scale)) break;
        --target;
        current = lower;
    }
    return target;
}

} // namespace engine_control
