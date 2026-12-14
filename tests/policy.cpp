#include "adaptive_cruise.hpp"
#include "vehicle_assists.hpp"
#include "auto_drive_mode.hpp"
#include "cruise_control.hpp"
#include "engine_braking_hold.hpp"
#include "cruise_shortcut.hpp"
#include "policy.hpp"
#include "skip_downshift.hpp"

#include <initializer_list>
#include <limits>

using namespace engine_control;

namespace {

bool settles_after_load_changes(float target, float acceleration_gain, float actuator_lag) {
    CruiseControl cruise;
    if (!cruise.engage(target, false)) return false;

    constexpr float dt = 0.01f;
    float speed = target;
    float actual_throttle = 0.0f;
    float maximum_settled_error = 0.0f;
    for (int tick = 0; tick < 14000; ++tick) {
        const auto requested_throttle = cruise.throttle(speed, dt);
        actual_throttle += (requested_throttle - actual_throttle) * dt / actuator_lag;
        // A simple longitudinal model with aerodynamic drag and a step change in grade.
        const auto grade_load = tick >= 5000 && tick < 9500 ? 0.38f : 0.0f;
        const auto road_load = 0.12f + 0.00055f * speed * speed + grade_load;
        speed += (acceleration_gain * actual_throttle - road_load) * dt;
        if ((tick >= 3500 && tick < 5000) || (tick >= 8000 && tick < 9500) || tick >= 12500) {
            maximum_settled_error = std::max(maximum_settled_error, std::abs(speed - target));
        }
    }
    return maximum_settled_error < 0.10f;
}

} // namespace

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
    if (cruise.target() != 30.0f || cruise.throttle(25.0f, 0.02f) <= 0.0f || !cruise.cancel()) return 9;
    if (cruise.target() || !cruise.can_resume() || cruise.throttle(25.0f, 0.02f) != 0.0f) return 10;
    if (!cruise.engage(20.0f, false) || cruise.target() != 20.0f ||
        !cruise.engage(20.0f, true) || cruise.target() != 30.0f ||
        !cruise.engage(24.0f, false) || cruise.target() != 24.0f ||
        !cruise.engage(24.0f, true) || cruise.target() != 30.0f) return 11;
    for (const float kmh : {35.0f, 75.0f, 120.0f}) {
        if (!settles_after_load_changes(kmh / 3.6f, 2.8f, 0.65f) ||
            !settles_after_load_changes(kmh / 3.6f, 12.0f, 0.45f)) return 12;
    }
    CruiseShortcut shortcut;
    if (shortcut.update(true, 0) != CruisePress::none ||
        shortcut.update(false, 10) != CruisePress::none ||
        shortcut.update(true, 100) != CruisePress::none ||
        shortcut.update(false, 160) != CruisePress::none ||
        shortcut.update(true, 290) != CruisePress::double_press ||
        shortcut.update(true, 700) != CruisePress::none) return 13;
    if (shortcut.update(false, 800) != CruisePress::none ||
        shortcut.update(true, 900) != CruisePress::none ||
        shortcut.update(false, 1249) != CruisePress::none ||
        shortcut.update(false, 1250) != CruisePress::single) return 14;
    if (shortcut.update(true, 1400) != CruisePress::none) return 15;
    shortcut.reset(true);
    if (shortcut.update(true, 2000) != CruisePress::none) return 16;
    const ShiftGear gears[]{
        {},
        {4.0f, {750, 0}},
        {3.0f, {750, 330}},
        {2.0f, {750, 300}},
        {1.5f, {750, 380}},
    };
    const auto read_gear = [&gears](unsigned gear) { return gears[gear]; };
    if (skip_downshift(4, 195, 750, 1.0f, read_gear) != 3 ||
        skip_downshift(4, 260, 750, 1.0f, read_gear) != 4 ||
        skip_downshift(4, 195, 380, 1.0f, read_gear) != 4 ||
        skip_downshift(4, 195, 750, 0.75f, read_gear) != 4 ||
        skip_downshift(4, 100, 750, 1.0f, read_gear) != 1) return 17;
    EngineBrakingHold hold;
    if (hold.update(false, 1000, 2000) != 0 ||
        hold.update(true, 1010, 2000) <= 1010 ||
        hold.update(true, 1800, 2000) <= 1800 ||
        hold.update(false, 1810, 2000) != 3810 ||
        hold.update(false, 2500, 2000) != 3810 ||
        hold.update(true, 2510, 0) <= 2510 ||
        hold.update(false, 2520, 0) != 2520) return 18;
    hold.reset();
    if (hold.update(false, 2530, 2000) != 0) return 19;
    if (skip_upshift(2, 5, 270, 750, 1.0f, read_gear) != 3 ||
        skip_upshift(2, 5, 270, 500, 1.0f, read_gear) != 2 ||
        skip_upshift(2, 5, 75, 750, 0.5f, read_gear) != 2 ||
        skip_upshift(2, 5, 310, 750, 0.75f, read_gear) != 4 ||
        skip_upshift(2, 3, 310, 750, 0.75f, read_gear) != 2) return 20;

    const CruisePose ego{{0, 0, 0}, {0, 0, 1}, 25};
    const auto ahead = lead_in_path(ego, {{0, 0, 54.5f}, {0, 0, 1}, 18});
    if (!ahead || ahead->gap != 50 || ahead->speed != 18 ||
        lead_in_path(ego, {{3.5f, 0, 54.5f}, {0, 0, 1}, 18}) ||
        lead_in_path(ego, {{0, 0, -54.5f}, {0, 0, 1}, 18}) ||
        lead_in_path(ego, {{0, 0, 54.5f}, {0, 0, -1}, 18})) return 21;
    const CruisePose at_boundary{{1.7f, 0, 54.5f}, {0, 0, 1}, 18};
    if (lead_in_path(ego, at_boundary) || !lead_in_path(ego, at_boundary, true)) return 23;
    const auto matching = adaptive_demand(30, 25, 50, *ahead);
    const auto stopped = adaptive_demand(30, 0, 20, {2, 0});
    const auto moving_again = adaptive_demand(30, 0, 50, {52, 3});
    if (matching.speed != 18 || matching.brake <= 0 ||
        stopped.speed != 0 || stopped.brake <= 0 ||
        moving_again.speed <= 0 || moving_again.brake != 0 ||
        adaptive_demand(30, 30, 20, {80, 45}).speed != 30) return 22;
    if (adaptive_demand(30, 8, 20, {2.5f, 3}).brake != 1.0f) return 24;
    if (adaptive_demand(30, 25, 20, {48, 17}).brake != 0.0f ||
        adaptive_demand(30, 25, 20, {25, 17}).brake <= 0.0f ||
        adaptive_demand(30, 25, 20, {25, 17}).urgent) return 25;
    const auto normal_brake = ramp_adaptive_brake(0.0f, {20.0f, 0.5f}, 0.05f);
    const auto cut_in = ramp_adaptive_brake(0.0f, {0.0f, 1.0f, true}, 0.05f);
    if (normal_brake <= 0.0f || normal_brake > 0.03f ||
        cut_in <= normal_brake || ramp_adaptive_brake(normal_brake, {20.0f, 0.0f}, 0.05f) != 0.0f) return 26;
    for (const float configured : {10.0f, 20.0f, 30.0f}) {
        if (approach_gap(configured, 0, 0) != 2.0f ||
            approach_gap(configured, 30.0f / 3.6f, 0) != configured ||
            approach_gap(configured, 15.0f / 3.6f, 0) != (configured + 2.0f) / 2.0f) return 27;
    }
    if (unassisted_steering(0.65f, 0.0f, 0.02f) != 0.65f ||
        std::abs(unassisted_steering(0.65f, -1.0f, 0.10f) - 0.56f) > 0.0001f ||
        launch_target(850.0f, 7000.0f) <= launch_target(750.0f, 5000.0f) ||
        launch_target(0.0f, 0.0f) != 0.0f) return 28;

    EmergencySignal signal;
    bool flashed = false;
    bool hazards = false;
    for (unsigned i = 0; i <= 170; ++i) {
        const auto speed = std::max(0.0f, 25.0f - static_cast<float>(i) * 0.15f);
        const auto lights = signal.update(1000 + i * 20, speed, 0.9f, true, true);
        flashed |= lights.flashing;
        hazards |= lights.hazards;
    }
    const auto leaving = signal.update(4420, 3.0f, 0.0f, true, true);
    if (!flashed || !hazards || leaving.flashing || leaving.hazards) return 29;
    return 0;
}
