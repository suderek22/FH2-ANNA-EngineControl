#pragma once

#include "car_probe.hpp"
#include "game_interface.hpp"
#include "policy.hpp"

struct FH2ModApi;
struct FH2Mod;

namespace engine_control::native_shift {

bool install(const FH2ModApi* api, FH2Mod* mod, void* game_base, Mode (*mode)());
bool needs_hud_sample();
void observe_hud(const CarSample* sample);
EngineControlTransmission transmission();

} // namespace engine_control::native_shift
