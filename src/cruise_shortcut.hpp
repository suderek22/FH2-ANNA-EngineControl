#pragma once

#include <cstdint>
#include <optional>

namespace engine_control {

enum class CruisePress { none, single, double_press };

class CruiseShortcut {
public:
    static constexpr std::uint64_t double_press_ms = 350;

    CruisePress update(bool pressed, std::uint64_t now) {
        const bool edge = pressed && !held_;
        held_ = pressed;
        if (first_press_) {
            const auto elapsed = now - *first_press_;
            if (edge && elapsed <= double_press_ms) {
                first_press_.reset();
                return CruisePress::double_press;
            }
            if (elapsed >= double_press_ms) {
                first_press_.reset();
                if (edge) first_press_ = now;
                return CruisePress::single;
            }
        }
        if (edge) first_press_ = now;
        return CruisePress::none;
    }

    void reset(bool pressed = true) {
        first_press_.reset();
        held_ = pressed;
    }

private:
    std::optional<std::uint64_t> first_press_;
    bool held_{true};
};

} // namespace engine_control
