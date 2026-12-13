#pragma once

#include <algorithm>
#include <cstdint>

namespace engine_control {

enum class IgnitionPhase : std::uint64_t { normal, off, cranking, catching };

constexpr std::uint64_t restart_lockout_ms = 1500;
constexpr std::uint64_t crank_ms = 650;
constexpr std::uint64_t idle_overlap_ms = 300;
constexpr std::uint64_t earliest_idle_prime_ms = 130;
constexpr std::uint64_t latest_idle_prime_ms = 400;
constexpr std::uint64_t catch_ms = 350;
constexpr std::uint64_t shutdown_gauge_ms = 600;
constexpr float crank_rpm = 220.0f;

struct IgnitionTiming {
    IgnitionPhase phase{};
    std::uint64_t since{};

    constexpr std::uint64_t pack() const {
        return (since << 2) | static_cast<std::uint64_t>(phase);
    }

    static constexpr IgnitionTiming unpack(std::uint64_t value) {
        return {static_cast<IgnitionPhase>(value & 3), value >> 2};
    }

    constexpr std::uint64_t elapsed(std::uint64_t now) const { return now >= since ? now - since : 0; }

    constexpr bool can_start(std::uint64_t now) const {
        return phase == IgnitionPhase::off && elapsed(now) >= restart_lockout_ms;
    }

    constexpr bool crank_complete(std::uint64_t now) const {
        return phase == IgnitionPhase::cranking && elapsed(now) >= crank_ms;
    }

    constexpr bool should_prime_idle(std::uint64_t now, std::uint64_t cue_end_ms) const {
        if (phase != IgnitionPhase::cranking || cue_end_ms == 0) return false;
        const auto desired = cue_end_ms > idle_overlap_ms ? cue_end_ms - idle_overlap_ms : 0;
        const auto start = std::clamp(desired, earliest_idle_prime_ms, latest_idle_prime_ms);
        return elapsed(now) >= start;
    }

    float animation(std::uint64_t now, std::uint64_t duration) const {
        const auto x = static_cast<float>(std::min(elapsed(now), duration)) / static_cast<float>(duration);
        return x * x * (3.0f - 2.0f * x);
    }
};

} // namespace engine_control
