#pragma once

struct FH2ModApi;
struct FH2Mod;

namespace engine_control::cruise_hud {

void register_layout(const FH2ModApi* api, FH2Mod* mod);
bool install(const FH2ModApi* api, FH2Mod* mod, void* game_base);

} // namespace engine_control::cruise_hud
