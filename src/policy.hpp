#pragma once

#include <algorithm>
#include <cmath>

namespace engine_control {

enum class Mode { eco, normal, sport };
enum class Transmission { automatic, manual, manual_with_clutch };

struct ShiftPoints {
    float upshift;
    float downshift;
};

inline ShiftPoints shift_points(Mode mode, Transmission transmission, ShiftPoints stock,
                                float idle, float redline) {
    if (mode == Mode::normal || transmission != Transmission::automatic) {
        return stock;
    }

    // Leave special shift decisions and unrecognized calibration data to the game.
    if (!std::isfinite(idle) || !std::isfinite(redline) || !std::isfinite(stock.upshift) ||
        !std::isfinite(stock.downshift) || idle < 0 || stock.downshift < idle ||
        stock.upshift <= stock.downshift || stock.upshift > redline) {
        return stock;
    }

    // Move both thresholds together to preserve the stock separation between them.
    const float offset = (redline - idle) * (mode == Mode::eco ? -0.10f : 0.10f);
    const float shift = std::clamp(offset, idle - stock.downshift, redline - stock.upshift);
    return {stock.upshift + shift, stock.downshift + shift};
}

} // namespace engine_control
