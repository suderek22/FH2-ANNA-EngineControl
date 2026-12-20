#pragma once

#include "car_probe.hpp"
#include "dashboard_telemetry.hpp"

struct FH2ModApi;
struct FH2Mod;

namespace engine_control::native_cruise {

bool install(const FH2ModApi* api, FH2Mod* mod, void* game_base);
bool available();
void observe(const CarSample* sample, const void* hud);
bool active();
enum class Wipers { automatic, off, low, high };
bool wipers_available();
Wipers wipers();
void cycle_wipers();

bool adaptive_available();
bool adaptive();
void toggle_adaptive();
bool can_resume();
int target_speed();
int speed_step();
const char* speed_units();
void toggle();
void resume();
void adjust(int direction);

void read_telemetry(const void* car, engine_telemetry::Snapshot& snapshot);

} // namespace engine_control::native_cruise
