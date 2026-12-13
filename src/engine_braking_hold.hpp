#pragma once

#include <cstdint>

namespace engine_control {

class EngineBrakingHold {
public:
    std::uint64_t update(bool braking, std::uint64_t now, std::uint64_t hold_ms) {
        if (braking) deadline_ = now + 250;
        else if (was_braking_) deadline_ = now + hold_ms;
        was_braking_ = braking;
        return deadline_;
    }

    void reset() { *this = {}; }

private:
    bool was_braking_{};
    std::uint64_t deadline_{};
};

} // namespace engine_control
