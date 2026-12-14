#pragma once

#include <stdint.h>

#define ENGINE_CONTROL_GAME_INTERFACE "FH2ANNAEngineControl.Game"
#define ENGINE_CONTROL_POLICY_INTERFACE "FH2ANNAEngineControl.Policy"

// The game adapter resolves the active local car on every call. These callbacks
// run on the game thread. Return unavailable outside a compatible driving context.
enum EngineControlIgnition { ignition_unavailable, ignition_off, ignition_on };
enum EngineControlTransmission { transmission_unavailable, transmission_automatic,
                                 transmission_manual, transmission_manual_with_clutch };

struct EngineControlGame {
    uint32_t size;
    EngineControlIgnition (*ignition)();
    int (*can_toggle_ignition)();
    // Revalidate the driving context and require a stationary car for shutdown.
    int (*set_ignition)(int on);
    EngineControlTransmission (*transmission)();
};

struct EngineControlPolicy {
    uint32_t size;
    // Call only at an ordinary automatic shift decision, after identifying the
    // transmission. The adapter owns stock protections and special shift paths.
    void (*adjust)(EngineControlTransmission transmission, float idle, float redline,
                   float* upshift, float* downshift);
};
