#include "auto_drive_mode.hpp"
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
    if (auto_mode.update(0.49f, 0, 3000) != Mode::eco ||
        auto_mode.update(0.50f, 1, 3000) != Mode::normal ||
        auto_mode.update(0.80f, 2, 3000) != Mode::sport ||
        auto_mode.update(0.79f, 100, 3000) != Mode::sport ||
        auto_mode.update(0.80f, 2000, 3000) != Mode::sport ||
        auto_mode.update(0.70f, 3000, 3000) != Mode::sport ||
        auto_mode.update(0.49f, 5999, 3000) != Mode::sport ||
        auto_mode.update(0.49f, 6000, 3000) != Mode::normal ||
        auto_mode.update(0.49f, 8999, 3000) != Mode::eco) return 4;

    auto_mode.reset();
    if (auto_mode.update(1.0f, 10000, 10000) != Mode::sport ||
        auto_mode.update(0.0f, 11000, 10000) != Mode::sport ||
        auto_mode.update(0.0f, 20999, 10000) != Mode::sport ||
        auto_mode.update(0.0f, 21000, 10000) != Mode::eco) return 5;
    return 0;
}
