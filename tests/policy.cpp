#include "policy.hpp"

#include <limits>

using namespace engine_control;

int main() {
    const ShiftPoints stock{5000, 2500};
    const auto eco = shift_points(Mode::eco, Transmission::automatic, stock, 800, 7000);
    const auto sport = shift_points(Mode::sport, Transmission::automatic, stock, 800, 7000);
    if (!(eco.upshift < stock.upshift && stock.upshift < sport.upshift &&
          eco.downshift < stock.downshift && stock.downshift < sport.downshift)) return 1;

    const auto normal = shift_points(Mode::normal, Transmission::automatic, stock, 800, 7000);
    const auto manual = shift_points(Mode::eco, Transmission::manual, stock, 800, 7000);
    const auto clutch = shift_points(Mode::sport, Transmission::manual_with_clutch, stock, 800, 7000);
    for (const auto actual : {normal, manual, clutch}) {
        if (actual.upshift != stock.upshift || actual.downshift != stock.downshift) return 2;
    }

    const auto near_idle = shift_points(Mode::eco, Transmission::automatic, {3200, 900}, 800, 7000);
    const auto near_limit = shift_points(Mode::sport, Transmission::automatic, {6900, 4500}, 800, 7000);
    if (near_idle.downshift != 800 || near_idle.upshift != 3100 ||
        near_limit.upshift != 7000 || near_limit.downshift != 4600) return 3;

    const auto invalid = shift_points(Mode::eco, Transmission::automatic, stock, 800,
                                      std::numeric_limits<float>::quiet_NaN());
    return invalid.upshift == stock.upshift && invalid.downshift == stock.downshift ? 0 : 4;
}
