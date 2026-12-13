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
    return invalid.upshift == stock.upshift && invalid.downshift == stock.downshift ? 0 : 3;
}
