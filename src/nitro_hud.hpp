#pragma once

#include <string>
#include <windows.h>

namespace engine_control::cruise_hud {

bool prepare_nitro_layout(HMODULE module, bool original_theme, std::string& xaml);

} // namespace engine_control::cruise_hud
