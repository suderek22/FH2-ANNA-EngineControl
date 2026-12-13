#pragma once

#include <cstdint>

namespace engine_control {

struct ShiftFrame {
    std::uint64_t time;
    float rpm;
    float speed;
    float throttle;
    int gear;
};

class ShiftTrace {
public:
    bool observe(ShiftFrame frame, ShiftFrame& before) {
        before = previous_;
        const bool changed = previous_valid_ && frame.time >= previous_.time &&
                             frame.time - previous_.time <= 250 &&
                             previous_.gear > 0 && frame.gear > 0 &&
                             previous_.gear != frame.gear;
        previous_ = frame;
        previous_valid_ = true;
        return changed;
    }

    void reset() { previous_valid_ = false; }

private:
    ShiftFrame previous_{};
    bool previous_valid_{};
};

} // namespace engine_control
