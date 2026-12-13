#pragma once

#include "car_probe.hpp"

struct FH2ModApi;
struct FH2Mod;

namespace engine_control::startup_audio {

void install(const FH2ModApi* api, FH2Mod* mod, void* game_base, const wchar_t* directory);
bool needs_hud_sample();
void observe(const CarSample* sample);
void play(const CarSample& car);

} // namespace engine_control::startup_audio
