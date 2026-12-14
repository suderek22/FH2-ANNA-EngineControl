#pragma once

#include "car_probe.hpp"
#include <cstdint>

struct FH2ModApi;
struct FH2Mod;

namespace engine_control::startup_audio {

void install(const FH2ModApi* api, FH2Mod* mod, void* game_base, const wchar_t* directory);
bool needs_hud_sample();
int model_year(const CarSample& car);
void observe(const CarSample* sample);
std::uint64_t play(const CarSample& car);

} // namespace engine_control::startup_audio
