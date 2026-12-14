#pragma once

#include <cmath>

namespace engine_control {

enum class Mode { eco, normal, sport, automatic };
enum class Transmission { automatic, manual, manual_with_clutch };

struct ShiftPoints {
    float upshift;
    float downshift;
};

constexpr float shift_scale(Mode mode) {
    switch (mode) {
    case Mode::eco: return 0.5f;
    case Mode::normal: return 0.75f;
    case Mode::sport:
    case Mode::automatic: return 1.0f;
    }
    return 1.0f;
}

inline ShiftPoints shift_points(Mode mode, Transmission transmission, ShiftPoints stock,
                                float idle, float redline) {
    if (transmission != Transmission::automatic || !std::isfinite(idle) ||
        !std::isfinite(redline) || idle < 0 || redline <= idle ||
        !std::isfinite(stock.upshift) || !std::isfinite(stock.downshift) ||
        stock.downshift < 0 || stock.upshift <= stock.downshift) {
        return stock;
    }
    const auto scale = shift_scale(mode);
    return {stock.upshift * scale, stock.downshift * scale};
}

} // namespace engine_control
