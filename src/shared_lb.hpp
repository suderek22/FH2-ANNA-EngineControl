#pragma once

#include "cruise_shortcut.hpp"

#include <cstdint>
#include <optional>

namespace engine_control {

struct SharedLbResult {
    bool nitro{};
    CruisePress cruise{CruisePress::none};
};

class SharedLb {
public:
    static constexpr std::uint64_t hold_ms = 500;

    SharedLbResult update(bool down, std::uint64_t now) {
        SharedLbResult result;
        if (down && !held_) {
            if (pending_ && now - *pending_ > CruiseShortcut::double_press_ms) {
                result.cruise = CruisePress::single;
                pending_.reset();
            }
            second_ = pending_.has_value();
            started_ = now;
            held_ = true;
            holding_ = false;
        }
        if (down && held_ && now - started_ >= hold_ms && !holding_) {
            holding_ = true;
            if (second_) result.cruise = CruisePress::single;
            pending_.reset();
        }
        if (!down && held_) {
            if (!holding_) {
                if (now - started_ >= hold_ms) {
                    if (second_) result.cruise = CruisePress::single;
                    pending_.reset();
                } else if (second_) {
                    result.cruise = CruisePress::double_press;
                    pending_.reset();
                } else {
                    pending_ = started_;
                }
            }
            held_ = false;
            holding_ = false;
            second_ = false;
        }
        if (!down && pending_ && now - *pending_ >= CruiseShortcut::double_press_ms) {
            result.cruise = CruisePress::single;
            pending_.reset();
        }
        result.nitro = down && holding_;
        return result;
    }

    void reset() { *this = {}; }

private:
    std::optional<std::uint64_t> pending_;
    std::uint64_t started_{};
    bool held_{};
    bool holding_{};
    bool second_{};
};

} // namespace engine_control
