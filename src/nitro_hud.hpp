#pragma once

#include <string>
#include <windows.h>

struct FH2Mod;
struct FH2ModApi;

namespace engine_control::cruise_hud {

bool prepare_nitro_layout(HMODULE module, bool original_theme, std::string& xaml);
#ifndef FH2_NITRO_HUD_TEST
bool write_nitro_mediaoverride_layout(const FH2ModApi* api, FH2Mod* mod, HMODULE module,
                                      const std::string& xaml);
#endif

} // namespace engine_control::cruise_hud
