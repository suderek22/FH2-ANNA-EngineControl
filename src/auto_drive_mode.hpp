#pragma once

#include "policy.hpp"

#include <cstdint>
#include <optional>

namespace engine_control {

class AutoDriveMode {
public:
    Mode update(float throttle, std::uint64_t now, std::uint64_t delay_ms) {
        const auto requested = throttle >= 0.8f ? Mode::sport :
                               throttle >= 0.5f ? Mode::normal : Mode::eco;
        track_below(below_sport_, requested != Mode::sport, now);
        track_below(below_normal_, requested == Mode::eco, now);
        if (!current_ || requested > *current_) {
            current_ = requested;
        } else if (*current_ == Mode::sport && waited(below_sport_, now, delay_ms)) {
            current_ = Mode::normal;
        }
        if (*current_ == Mode::normal && waited(below_normal_, now, delay_ms)) current_ = Mode::eco;
        return *current_;
    }

    void reset() {
        current_.reset();
        below_sport_.reset();
        below_normal_.reset();
    }

private:
    static void track_below(std::optional<std::uint64_t>& since, bool below, std::uint64_t now) {
        if (!below) since.reset();
        else if (!since) since = now;
    }

    static bool waited(const std::optional<std::uint64_t>& since, std::uint64_t now, std::uint64_t delay) {
        return since && now - *since >= delay;
    }

    std::optional<Mode> current_;
    std::optional<std::uint64_t> below_sport_;
    std::optional<std::uint64_t> below_normal_;
};

} // namespace engine_control
