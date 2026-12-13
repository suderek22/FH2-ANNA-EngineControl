#pragma once

#include <cstdint>

namespace engine_control::settings {

void load();
float starter_volume();
bool set_starter_volume(float value);
std::uint64_t auto_mode_drop_delay_ms();
unsigned cruise_step();
unsigned cruise_shortcut();
bool set_cruise_step(unsigned value);
bool set_cruise_shortcut(unsigned value);
bool allow_skip_downshifts();
bool set_allow_skip_downshifts(bool value);
bool show_cruise_hud();
bool set_show_cruise_hud(bool value);

} // namespace engine_control::settings
