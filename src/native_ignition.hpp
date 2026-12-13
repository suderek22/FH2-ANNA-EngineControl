#pragma once

#include "car_probe.hpp"
#include "game_interface.hpp"

struct FH2ModApi;
struct FH2Mod;

namespace engine_control::native_ignition {

bool install(const FH2ModApi* api, FH2Mod* mod, void* game_base);
EngineControlIgnition state();
bool can_toggle();
const char* transition_label();
bool set(bool running);
bool needs_hud_sample();
void observe_hud(const CarSample* sample);

} // namespace engine_control::native_ignition
