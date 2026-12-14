#pragma once

#include "car_probe.hpp"

struct FH2ModApi;
struct FH2Mod;

namespace engine_control::parking_sensors {

bool install(const FH2ModApi* api, FH2Mod* mod, void* game_base);
void observe(const CarSample* sample);

} // namespace engine_control::parking_sensors
