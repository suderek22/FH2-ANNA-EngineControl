#pragma once

#include "car_probe.hpp"
#include "dashboard_telemetry.hpp"

struct FH2ModApi;
struct FH2Mod;

namespace engine_control::parking_sensors {

bool install(const FH2ModApi* api, FH2Mod* mod, void* game_base);
void observe(const CarSample* sample);

void read_telemetry(engine_telemetry::Snapshot& snapshot);

} // namespace engine_control::parking_sensors
