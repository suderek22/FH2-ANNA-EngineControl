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
    float accelerator;
    float brake;
    int gear;
    unsigned presentation_engine;
};

// For use on the game thread. Calls the local car getters and reads a snapshot.
bool supports_car_probe(const void* game_base);
bool supports_controller_sample(const void* game_base);
bool visit_player_car_roster(const void* game_base, void (*visit)(const void*, int, void*), void* user);
bool sample_local_car(const void* game_base, CarSample& sample);

void* hud_sample_site(void* game_base);
bool sample_speedometer(const void* hud, const void* state, CarSample& sample);

} // namespace engine_control
