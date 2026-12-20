#pragma once

#include "car_probe.hpp"
#include "game_interface.hpp"

struct FH2ModApi;
struct FH2Mod;

namespace engine_control::native_ignition {

bool install(const FH2ModApi* api, FH2Mod* mod, void* game_base);
EngineControlIgnition state();
int telemetry_phase(const CarSample& car);
bool can_toggle();
bool in_local_free_roam(const CarSample& car);
bool steering_unassisted(const void* car);
bool engine_running(const CarSample& car);
bool driving_with_engine(const CarSample& car);
bool set(bool running);
bool needs_hud_sample();
void observe_hud(const CarSample* sample);

} // namespace engine_control::native_ignition
