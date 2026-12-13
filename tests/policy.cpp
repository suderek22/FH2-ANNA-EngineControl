#include "auto_drive_mode.hpp"
#include "cruise_control.hpp"
#include "policy.hpp"

#include <initializer_list>
#include <limits>

using namespace engine_control;

int main() {
    const ShiftPoints stock{6000, 3000};
    const auto eco = shift_points(Mode::eco, Transmission::automatic, stock, 800, 7000);
    const auto normal = shift_points(Mode::normal, Transmission::automatic, stock, 800, 7000);
    if (eco.upshift != 3000 || eco.downshift != 1500 ||
        normal.upshift != 4500 || normal.downshift != 2250) return 1;

    const auto sport = shift_points(Mode::sport, Transmission::automatic, stock, 800, 7000);
    const auto manual = shift_points(Mode::eco, Transmission::manual, stock, 800, 7000);
    const auto clutch = shift_points(Mode::normal, Transmission::manual_with_clutch, stock, 800, 7000);
    for (const auto actual : {sport, manual, clutch}) {
        if (actual.upshift != stock.upshift || actual.downshift != stock.downshift) return 2;
    }

    const auto invalid = shift_points(Mode::eco, Transmission::automatic, stock, 800,
                                      std::numeric_limits<float>::quiet_NaN());
    if (invalid.upshift != stock.upshift || invalid.downshift != stock.downshift) return 3;

    AutoDriveMode auto_mode;
    if (auto_mode.update(0.59f, 0, 3000) != Mode::eco ||
        auto_mode.update(0.65f, 100, 3000) != Mode::eco ||
        auto_mode.update(0.59f, 500, 3000) != Mode::eco ||
        auto_mode.update(0.60f, 1000, 3000) != Mode::eco ||
        auto_mode.update(0.60f, 1999, 3000) != Mode::eco ||
        auto_mode.update(0.60f, 2000, 3000) != Mode::normal ||
        auto_mode.update(0.80f, 2001, 3000) != Mode::sport ||
        auto_mode.update(0.79f, 2100, 3000) != Mode::sport ||
        auto_mode.update(0.80f, 4000, 3000) != Mode::sport ||
        auto_mode.update(0.70f, 5000, 3000) != Mode::sport ||
        auto_mode.update(0.59f, 7999, 3000) != Mode::sport ||
        auto_mode.update(0.59f, 8000, 3000) != Mode::normal ||
        auto_mode.update(0.59f, 10998, 3000) != Mode::normal ||
        auto_mode.update(0.59f, 10999, 3000) != Mode::eco) return 4;

    auto_mode.reset();
    if (auto_mode.update(0.65f, 0, 3000) != Mode::eco ||
        auto_mode.update(0.80f, 1, 3000) != Mode::sport) return 5;

    auto_mode.reset();
    if (auto_mode.update(1.0f, 10000, 10000) != Mode::sport ||
        auto_mode.update(0.0f, 11000, 10000) != Mode::sport ||
        auto_mode.update(0.0f, 20999, 10000) != Mode::sport ||
        auto_mode.update(0.0f, 21000, 10000) != Mode::eco) return 6;
    CruiseControl cruise;
    if (cruise.engage(2.0f, false) || cruise.engage(25.0f, true)) return 7;
    if (!cruise.engage(25.0f, false)) return 8;
    cruise.adjust(5.0f);
    if (cruise.target() != 30.0f || cruise.throttle(25.0f, 0.02f) <= 0.0f ||
        cruise.throttle(31.0f, 0.02f) != 0.0f || !cruise.cancel()) return 9;
    if (cruise.target() || !cruise.can_resume() || cruise.throttle(25.0f, 0.02f) != 0.0f) return 10;
    if (!cruise.engage(20.0f, false) || cruise.target() != 20.0f ||
        !cruise.engage(20.0f, true) || cruise.target() != 30.0f) return 11;
    return 0;
}
