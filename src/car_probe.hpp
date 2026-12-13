#pragma once

namespace engine_control {

struct CarSample {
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

} // namespace engine_control
