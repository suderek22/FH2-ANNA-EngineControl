#pragma once

namespace engine_control {

struct CarSample {
    const void* car;
    const void* state;
    float rpm;
    float redline;
    float limiter;
    float speed;
    float throttle;
    int gear;
    unsigned presentation_engine;
};

// For use on the game thread. Calls the local car getters and reads a snapshot.
bool supports_car_probe(const void* game_base);
bool sample_local_car(const void* game_base, CarSample& sample);

// Reads Main/Shifting from the current local profile on the game thread.
// Returns -1 if the profile or its value is unavailable.
int read_profile_shifting(const void* game_base);

void* shift_probe_site(void* game_base);
bool sample_speedometer(const void* hud, const void* state, CarSample& sample);

} // namespace engine_control
