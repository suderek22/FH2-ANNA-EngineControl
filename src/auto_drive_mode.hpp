#pragma once

#include "policy.hpp"

#include <cstdint>
#include <optional>

namespace engine_control {

class AutoDriveMode {
public:
    Mode update(float throttle, std::uint64_t now, std::uint64_t delay_ms) {
        const auto requested = throttle >= 0.8f ? Mode::sport :
                               throttle >= 0.6f ? Mode::normal : Mode::eco;
        track_condition(below_sport_, requested != Mode::sport, now);
        track_condition(below_normal_, requested == Mode::eco, now);
        track_condition(normal_requested_, current_ == Mode::eco && requested == Mode::normal, now);

        if (requested == Mode::sport) current_ = Mode::sport;
        else if (current_ == Mode::eco && waited(normal_requested_, now, 1000)) current_ = Mode::normal;
        else if (current_ == Mode::sport && waited(below_sport_, now, delay_ms)) current_ = Mode::normal;

        if (current_ == Mode::normal && waited(below_normal_, now, delay_ms)) current_ = Mode::eco;
        return current_;
    }

    void reset() { *this = {}; }

private:
    static void track_condition(std::optional<std::uint64_t>& since, bool met, std::uint64_t now) {
        if (!met) since.reset();
        else if (!since) since = now;
    }

    static bool waited(const std::optional<std::uint64_t>& since, std::uint64_t now, std::uint64_t delay) {
        return since && now - *since >= delay;
    }

    Mode current_ = Mode::eco;
    std::optional<std::uint64_t> normal_requested_;
    std::optional<std::uint64_t> below_sport_;
    std::optional<std::uint64_t> below_normal_;
};

} // namespace engine_control
