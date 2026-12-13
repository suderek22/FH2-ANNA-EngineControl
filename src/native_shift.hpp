#pragma once

#include "car_probe.hpp"
#include "game_interface.hpp"
#include "policy.hpp"

#include <atomic>

struct FH2ModApi;
struct FH2Mod;

namespace engine_control::native_shift {

bool install(const FH2ModApi* api, FH2Mod* mod, void* game_base, const std::atomic<Mode>& mode);
bool needs_hud_sample();
void observe_hud(const CarSample* sample);
EngineControlTransmission transmission();
bool trace_thresholds(const CarSample& sample, int gear, ShiftPoints& stock, ShiftPoints& adjusted);

} // namespace engine_control::native_shift
