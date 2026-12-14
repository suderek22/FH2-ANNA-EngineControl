#pragma once

#include "policy.hpp"

#include <cstdint>

namespace engine_control::settings {

enum class VehicleOption {
    emergency_signal, emergency_hazards, neutral, manual_reverse,
    parking_sensors, radio_ignition, launch_control, launch_notification, steering_memory, count
};

int vehicle_option(VehicleOption id);
bool set_vehicle_option(VehicleOption id, int value);
unsigned emergency_cutoff_year();

void load();
float starter_volume();
bool set_starter_volume(float value);
std::uint64_t auto_mode_drop_delay_ms();
unsigned cruise_step();
unsigned following_distance();
bool set_following_distance(unsigned meters);
bool allow_skip_upshifts();
bool set_allow_skip_upshifts(bool value);
unsigned cruise_shortcut();
bool set_cruise_step(unsigned value);
bool set_cruise_shortcut(unsigned value);
bool allow_skip_downshifts();
bool set_allow_skip_downshifts(bool value);
Mode saved_drive_mode();
bool set_drive_mode(Mode mode);
bool engine_braking_plus();
bool set_engine_braking_plus(bool value);
std::uint64_t engine_braking_hold_ms();
bool sync_headlights();
bool set_sync_headlights(bool value);
bool show_cruise_hud();
bool set_show_cruise_hud(bool value);

} // namespace engine_control::settings
