#pragma once

#include <cstdint>

namespace engine_control::settings {

void load();
float starter_volume();
bool set_starter_volume(float value);
std::uint64_t auto_mode_drop_delay_ms();

} // namespace engine_control::settings
